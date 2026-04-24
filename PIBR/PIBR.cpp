#include "PRAC.hpp" // Включаем определения из PRAC.hpp
#include <chrono>   // Для кроссплатформенного замера времени

class PassonCompiler {
    std::vector<uint8_t> bin;
    std::map<std::string, uint32_t> vars;
    std::map<std::string, uint32_t> labels;
    std::map<uint32_t, std::string> pending_jumps;
    uint32_t next_var = 0;

    uint32_t getVar(const std::string& name) {
        if (vars.find(name) == vars.end()) vars[name] = next_var++;
        return vars[name];
    }

public:
    void emit(uint8_t b) { bin.push_back(b); }
    void emit32(uint32_t v) { uint8_t* p = (uint8_t*)&v; for (int i = 0; i < 4; i++) bin.push_back(p[i]); }
    void emit64(int64_t v) { uint8_t* p = (uint8_t*)&v; for (int i = 0; i < 8; i++) bin.push_back(p[i]); }

    void compileLine(const std::string& line) {
        std::istringstream iss(line);
        std::string token;
        iss >> token;

        if (token.empty() || token[0] == '#') return;

        // Метки
        if (token[0] == ':') {
            labels[token.substr(1)] = (uint32_t)bin.size();
            return;
        }

        std::map<std::string, uint32_t> func_names;
        uint32_t next_func_id = 1;

        if (token == "func") {
            std::string fName; iss >> fName;
            func_names[fName] = next_func_id++;
            emit(0x71);
            emit32(func_names[fName]);
            uint32_t patch_addr = bin.size();
            emit32(0);
            labels[fName] = bin.size();
            uint32_t start_pc = bin.size();
            std::memcpy(&bin[patch_addr], &start_pc, 4);
        }
        else if (token == "call") {
            std::string fName; iss >> fName;
            emit(0x72);
            emit32(func_names[fName]);
        }
        else if (token == "endfunc") {
            emit(0x06); // RET
        }
        // Переменные
        else if (token == "var") {
            std::string name, eq, val;
            iss >> name >> eq;
            std::getline(iss, val);
            val.erase(0, val.find_first_not_of(" \t"));

            uint32_t v = getVar(name);
            if (val[0] == '"') {
                std::string sval = val.substr(1, val.find_last_of('"') - 1);
                emit(0x42); emit32(v); emit32(sval.length());
                for (char c : sval) emit(c);
            }
            else if (val.find('.') != std::string::npos) {
                emit(0x41); emit32(v);
                double d = std::stod(val);
                uint8_t buf[8]; std::memcpy(buf, &d, 8);
                for (int i = 0; i < 8; ++i) bin.push_back(buf[i]);
            }
            else {
                emit(0x40); emit32(v); emit64(std::stoll(val));
            }
        }
        // Сравнение
        else if (token == "cmp") {
            std::string a, op_sign, b, arrow, res;
            iss >> a >> op_sign >> b >> arrow >> res;
            if (op_sign == "==") emit(0x36); // Используем 0x36 для INT сравнения
            else if (op_sign == ">") emit(0x37);
            else if (op_sign == "<") emit(0x38);
            emit32(getVar(res)); emit32(getVar(a)); emit32(getVar(b));
        }
        // Условия и прыжки
        else if (token == "if") {
            std::string res_var, go_token, label_name;
            iss >> res_var >> go_token >> label_name;
            emit(0x04); // JNZ (Прыжок, если не 0)
            emit32(getVar(res_var));
            pending_jumps[(uint32_t)bin.size()] = label_name;
            emit32(0);
        }
        else if (token == "goto") {
            std::string label_name; iss >> label_name;
            emit(0x02);
            pending_jumps[(uint32_t)bin.size()] = label_name;
            emit32(0);
        }
        // Математика
        else if (token == "add") { std::string a, b, r; iss >> a >> b >> r; emit(0x10); emit32(getVar(r)); emit32(getVar(a)); emit32(getVar(b)); }
        else if (token == "sub") { std::string a, b, r; iss >> a >> b >> r; emit(0x11); emit32(getVar(r)); emit32(getVar(a)); emit32(getVar(b)); }
        else if (token == "mul") { std::string a, b, r; iss >> a >> b >> r; emit(0x12); emit32(getVar(r)); emit32(getVar(a)); emit32(getVar(b)); }
        else if (token == "div") { std::string a, b, r; iss >> a >> b >> r; emit(0x13); emit32(getVar(r)); emit32(getVar(a)); emit32(getVar(b)); }
        else if (token == "mod") { std::string a, b, r; iss >> a >> b >> r; emit(0x14); emit32(getVar(r)); emit32(getVar(a)); emit32(getVar(b)); }
        else if (token == "inc") { std::string a; iss >> a; emit(0x15); emit32(getVar(a)); }
        else if (token == "dec") { std::string a; iss >> a; emit(0x16); emit32(getVar(a)); }

        // Ввод/Вывод
        else if (token == "print") {
            std::string name; iss >> name;
            emit(0x50); emit32(getVar(name));
            emit(0x51); // Перенос строки
        }
        else if (token == "input") {
            std::string name; iss >> name;
            emit(0x52); emit32(getVar(name));
        }
        // Плагины и Память
        else if (token == "plugin") {
            std::string pName, cmd, arg; iss >> pName >> cmd >> arg;
            emit(0x70);
            emit((uint8_t)pName.length());
            for (char c : pName) emit(c);
            emit32(std::stoi(cmd)); emit32(getVar(arg));
        }
        else if (token == "cast") {
            std::string name, type_goal; iss >> name >> type_goal;
            if (type_goal == "int") emit(0x45);
            else if (type_goal == "str") emit(0x46);
            emit32(getVar(name));
        }
        else if (token == "typeof") {
            std::string res, target; iss >> res >> target;
            emit(0x47); emit32(getVar(res)); emit32(getVar(target));
        }
        else if (token == "import") {
            std::string libName; iss >> libName;
            emit(0x73);
            emit((uint8_t)libName.length());
            for (char c : libName) emit(c);
        }
    }

    void compile(const std::string& source) {
        std::istringstream stream(source);
        std::string line;
        while (std::getline(stream, line)) {
            compileLine(line);
        }

        // Исправлено: использование классического итератора для совместимости
        for (auto it = pending_jumps.begin(); it != pending_jumps.end(); ++it) {
            uint32_t pos = it->first;
            std::string name = it->second;
            if (labels.count(name)) {
                uint32_t addr = labels[name];
                std::memcpy(&bin[pos], &addr, 4);
            }
            else {
                std::cerr << "Warning: Label not found -> " << name << "\n";
            }
        }
        emit(0x00); // HALT
    }

    std::vector<uint8_t> get() { return bin; }
};

class SysPlugin : public IPlugin {
public:
    std::string getName() override { return "Sys"; }
    void execute(uint32_t cmd, uint32_t start_cell, PVM* vm) override {
        if (vm == nullptr) return;
        if (cmd == 1) {
#ifdef _WIN32
            system("cls");
#else
            system("clear");
#endif
        }
        else if (cmd == 2) {
            auto now = std::chrono::high_resolution_clock::now();
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            vm->cells[start_cell].v_int = ms;
            vm->cells[start_cell].type = T_INT;
        }
    }
};

std::vector<std::string> get_libs(int argc, char* argv[]) {
    std::vector<std::string> libs;
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "-l" && i + 1 < argc) {
            libs.push_back(argv[i + 1]);
        }
    }
    return libs;
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleCP(65001);
    SetConsoleOutputCP(65001);
#endif

    if (argc > 1) {
        std::string mode = argv[1];
        auto libs_to_load = get_libs(argc, argv);

        if (mode == "-pasm" && argc > 2) {
            std::string srcPath = argv[2];
            std::ifstream infile(srcPath);
            if (!infile.is_open()) return 1;

            std::stringstream buffer;
            buffer << infile.rdbuf();
            std::string source = buffer.str();

            PassonCompiler compiler;
            compiler.compile(source);
            std::vector<uint8_t> bytecode = compiler.get();

            std::string outName = srcPath.substr(0, srcPath.find_last_of(".")) + ".psrb";
            std::ofstream outfile(outName, std::ios::binary);
            outfile.write((char*)bytecode.data(), bytecode.size());
            outfile.close();

            PVM vm(bytecode, 100000);
            vm.loadPlugin(std::make_shared<SysPlugin>());
            for (size_t i = 0; i < libs_to_load.size(); ++i) vm.loadLibrary(libs_to_load[i]);

            std::cout << "--- Running PVM (Interpreter) ---" << std::endl;
            vm.run();
        }
        else if (mode == "-pbuild" && argc > 2) {
            std::ifstream infile(argv[2], std::ios::binary);
            if (!infile) return 1;
            std::vector<uint8_t> bytecode((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());

            std::string outCppName = std::string(argv[2]).substr(0, std::string(argv[2]).find_last_of(".")) + ".cpp";

            AOTCompiler aot;
            // Исправлено: вызов с 3 аргументами, как в PRAC.hpp
            aot.compile(bytecode, 100000, outCppName);
            std::cout << "--- Done! AOT generated (Plugin loading in AOT is work-in-progress) ---" << std::endl;
        }
        else {
            std::string filename = argv[1];
            if (filename.find(".psrb") == std::string::npos) {
                std::cerr << "Error: File must be a .psrb binary!" << std::endl;
                return 1;
            }

            std::ifstream infile(filename, std::ios::binary);
            if (!infile) return 1;

            std::vector<uint8_t> code((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());

            PVM vm(code, 100000);
            vm.loadPlugin(std::make_shared<SysPlugin>());
            for (size_t i = 0; i < libs_to_load.size(); ++i) vm.loadLibrary(libs_to_load[i]);

            std::cout << "--- Running PVM ---" << std::endl;
            vm.run();
        }
    }
    else {
        std::cout << "Usage:\n"
            << "  PIBR -pasm <file.ps> [-l lib1.dll]\n"
            << "  PIBR -pbuild <file.psrb>\n"
            << "  PIBR <file.psrb> [-l lib1.dll]\n";
    }
    return 0;
}