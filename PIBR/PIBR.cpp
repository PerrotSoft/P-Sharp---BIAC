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

        // Линковка прыжков
        for (auto const& [pos, name] : pending_jumps) {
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

// --- Кроссплатформенный тестовый плагин ---
class SysPlugin : public IPlugin {
public:
    std::string getName() override { return "Sys"; }
    void execute(uint32_t cmd, uint32_t start_cell, PVM* vm) override {
        if (vm == nullptr) return; // Защита от AOT вызовов
        if (cmd == 1) {
#ifdef _WIN32
            system("cls");
#else
            system("clear");
#endif
        }
        else if (cmd == 2) {
            // Кроссплатформенный замер миллисекунд
            auto now = std::chrono::high_resolution_clock::now();
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            vm->cells[start_cell].v_int = ms;
            vm->cells[start_cell].type = T_INT;
        }
    }
};

int main(int argc, char* argv[]) {
    // Включаем поддержку UTF-8 для Windows
#ifdef _WIN32
    SetConsoleCP(65001);
    SetConsoleOutputCP(65001);
#endif

    if (argc > 1) {
        std::string mode = argv[1];

        // --- РЕЖИМ 1: ПРЯМАЯ КОМПИЛЯЦИЯ И ЗАПУСК (-pasm) ---
        if (mode == "-pasm" && argc > 2) {
            std::ifstream infile(argv[2]);
            if (!infile.is_open()) {
                std::cerr << "Error: Could not open source file." << std::endl;
                return 1;
            }
            std::stringstream buffer;
            buffer << infile.rdbuf();
            std::string source = buffer.str();

            PassonCompiler compiler;
            compiler.compile(source);
            std::vector<uint8_t> bytecode = compiler.get();

            std::string outName = argv[2];
            size_t lastDot = outName.find_last_of(".");
            if (lastDot != std::string::npos) outName = outName.substr(0, lastDot);
            outName += ".psrb";

            std::ofstream outfile(outName, std::ios::binary);
            outfile.write((char*)bytecode.data(), bytecode.size());
            outfile.close();

            std::cout << "--- Compiled to: " << outName << " ---" << std::endl;

            PVM vm(bytecode, 100000);
            vm.loadPlugin(std::make_shared<SysPlugin>());
            std::cout << "--- Running PVM (Interpreter) ---" << std::endl;
            vm.run();
        }

        // --- РЕЖИМ 2: AOT ТРАНСЛЯЦИЯ В C++ (-pbuild) ---
        else if (mode == "-pbuild" && argc > 2) {
            std::ifstream infile(argv[2], std::ios::binary);
            if (!infile) {
                std::cerr << "Error: Could not open bytecode file." << std::endl;
                return 1;
            }

            std::vector<uint8_t> bytecode((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());
            infile.close();

            std::string outCppName = argv[2];
            size_t lastDot = outCppName.find_last_of(".");
            if (lastDot != std::string::npos) outCppName = outCppName.substr(0, lastDot);
            outCppName += ".cpp";

            std::cout << "--- Translating Bytecode to C++: " << outCppName << " ---" << std::endl;

            AOTCompiler aot;
            aot.compile(bytecode, 100000, outCppName);

            std::cout << "--- Done! Use 'g++ " << outCppName << " -o program' to build binary ---" << std::endl;
        }

        // --- РЕЖИМ 3: ЗАПУСК ГОТОВОГО БАЙТ-КОДА (.psrb) ---
        else {
            UINT64 vmm = 100000;
            if (argc > 2) vmm = std::stoull(argv[2]);

            std::ifstream infile(argv[1], std::ios::binary);
            if (!infile) {
                std::cerr << "Failed to open file: " << argv[1] << std::endl;
                return 1;
            }
            std::vector<uint8_t> code((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());

            PVM vm(code, vmm);
            vm.loadPlugin(std::make_shared<SysPlugin>());

            std::cout << "--- Running PVM ---" << std::endl;
            vm.run();
        }
    }
    else {
        std::cout << "ParrotSoft PIBR Multi-Toolchain\n";
        std::cout << "Usage:\n";
        std::cout << "  PIBR -pasm <file.pas>    (Compile and Run)\n";
        std::cout << "  PIBR -pbuild <file.psrb> (Translate Bytecode to C++)\n";
        std::cout << "  PIBR <file.psrb> [mem]   (Run in Virtual Machine)\n";
    }
    return 0;
}