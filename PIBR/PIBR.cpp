#include "PRAC.hpp" // Включаем определения из PRAC.hpp
#include <chrono>   // Для кроссплатформенного замера времени
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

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
        else if (token == "get_info") {
            std::string resVar;
            iss >> resVar;
            emit(0x61);
            emit32(getVar(resVar));
        }
        else if (token == "system") {
            std::string varName;
            iss >> varName;
            emit(0x60);
            emit32(getVar(varName));
        }
    }

    void compile(const std::string& source) {
        std::istringstream stream(source);
        std::string line;
        while (std::getline(stream, line)) {
            compileLine(line);
        }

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

std::vector<std::string> get_libs(int argc, char* argv[]) {
    std::vector<std::string> libs;
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "-l" && i + 1 < argc) {
            libs.push_back(argv[i + 1]);
        }
    }
    return libs;
}

void loadPraLibraries(PVM& vm, std::ifstream& file) {
    std::string libLine;
    if (std::getline(file, libLine)) {
        std::stringstream ss(libLine);
        std::string lib;
        while (ss >> lib) {
            vm.loadLibrary(lib);
        }
    }
}
bool hasGUI() {
#ifdef _WIN32
    // На Windows консоль почти всегда имеет доступ к GUI, 
    // но можно проверить дескриптор окна.
    return GetConsoleWindow() != NULL;
#elif defined(__ANDROID__)
    return false;
#else
    // На Linux проверяем переменные сессии
    return std::getenv("DISPLAY") != NULL || std::getenv("WAYLAND_DISPLAY") != NULL;
#endif
}

std::string openSaveDialog() {
    std::string path = "";

    if (!hasGUI()) {
        std::cout << "GUI not detected. Enter full path to save: ";
        std::getline(std::cin, path);
        return path;
    }

#ifdef _WIN32
    char szFile[260] = { 0 };
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "All Files\0*.*\0Passon Script\0*.ps\0Compiled Passon\0*.psrb\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;

    if (GetSaveFileNameA(&ofn)) {
        path = szFile;
    }
#elif defined(__ANDROID__)
    std::cout << "Enter full path to save: ";
    std::getline(std::cin, path);
#else
    // Linux (Zenity)
    char buffer[128];
    std::string result = "";
    // Проверяем, установлен ли zenity в системе перед вызовом
    if (system("command -v zenity > /dev/null 2>&1") == 0) {
        FILE* pipe = popen("zenity --file-selection --save --confirm-overwrite 2>/dev/null", "r");
        if (pipe) {
            while (fgets(buffer, sizeof(buffer), pipe) != NULL) result += buffer;
            pclose(pipe);
            if (!result.empty() && result.back() == '\n') result.pop_back();
            path = result;
        }
    }

    if (path.empty()) {
        std::cout << "Zenity failed or cancelled. Enter path manually: ";
        std::getline(std::cin, path);
    }
#endif
    return path;
}
int processAction(int argc, char* argv[]) {
    if (argc < 2) return -1;

    std::string mode = argv[1];
    auto libs_to_load = get_libs(argc, argv);

    if (mode == "-pasm" && argc > 2) {
        std::string srcPath = argv[2];
        std::ifstream infile(srcPath);
        if (!infile.is_open()) return 1;

        std::stringstream buffer;
        buffer << infile.rdbuf();

        PassonCompiler compiler;
        compiler.compile(buffer.str());
        std::vector<uint8_t> bytecode = compiler.get();

        std::string outName = srcPath.substr(0, srcPath.find_last_of(".")) + ".psrb";
        std::ofstream outfile(outName, std::ios::binary);
        outfile.write((char*)bytecode.data(), bytecode.size());
        outfile.close();

        PVM vm(bytecode, 100000);
        for (size_t i = 0; i < libs_to_load.size(); ++i) {
            vm.loadLibrary(libs_to_load[i]);
        }

        std::cout << "--- Running PVM (Interpreter) ---" << std::endl;
        vm.run();
        return 0;
    }

    if (mode == "-pbuild" && argc > 2) {
        std::ifstream infile(argv[2], std::ios::binary);
        if (!infile) {
            std::cerr << "Error: Could not open file " << argv[2] << std::endl;
            return 1;
        }

        std::vector<uint8_t> bytecode((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());
        infile.close();

        bool packMode = false;
        uint32_t mem_size = 100000;

        for (int i = 3; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--rpa") {
                packMode = true;
            }
            else if (isdigit(arg[0])) {
                mem_size = (uint32_t)std::stoul(arg);
            }
        }

        if (packMode) {
            std::string outPraName = std::string(argv[2]);
            size_t dot = outPraName.find_last_of(".");
            if (dot != std::string::npos) outPraName = outPraName.substr(0, dot);
            outPraName += ".pra";

            std::ofstream outfile(outPraName, std::ios::binary);
            for (size_t i = 0; i < libs_to_load.size(); ++i) {
                outfile << libs_to_load[i] << (i == libs_to_load.size() - 1 ? "" : " ");
            }
            outfile << "\n";
            outfile.write((char*)bytecode.data(), bytecode.size());
            outfile.close();
            std::cout << "--- Done! Compiled to .pra with embedded library list ---" << std::endl;
        }
        else {
            std::string outCppName = std::string(argv[2]);
            size_t dot = outCppName.find_last_of(".");
            if (dot != std::string::npos) outCppName = outCppName.substr(0, dot);
            outCppName += ".cpp";

            AOTCompiler aot;
            aot.compile(bytecode, mem_size, outCppName, libs_to_load);

            std::cout << "--- Done! AOT generated (" << outCppName << ") with " << libs_to_load.size() << " plugins ---" << std::endl;
            std::cout << "Initial memory size: " << mem_size << " cells." << std::endl;
        }
        return 0;
    }

    std::string filename = argv[1];
    if (filename.find(".psrb") == std::string::npos && filename.find(".pra") == std::string::npos) {
        std::cerr << "Error: File must be a .psrb or .pra binary!" << std::endl;
        return 1;
    }

    std::ifstream infile(filename, std::ios::binary);
    if (!infile) return 1;

    if (filename.find(".pra") != std::string::npos) {
        PVM vm(std::vector<uint8_t>(), 100000);
        loadPraLibraries(vm, infile);

        std::vector<uint8_t> code((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());
        vm.setCode(code);

        for (const auto& lib : libs_to_load) {
            vm.loadLibrary(lib);
        }

        std::cout << "--- Running PVM (.pra) ---" << std::endl;
        vm.run();
    }
    else {
        std::vector<uint8_t> code((std::istreambuf_iterator<char>(infile)), std::istreambuf_iterator<char>());
        PVM vm(code, 100000);
        for (const auto& lib : libs_to_load) {
            vm.loadLibrary(lib);
        }
        std::cout << "--- Running PVM (.psrb) ---" << std::endl;
        vm.run();
    }
    return 0;
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleCP(65001);
    SetConsoleOutputCP(65001);
#endif

    if (argc > 1) {
        return processAction(argc, argv);
    }

    std::cout << "--- PIBR Interactive Console (parrotsoft) ---" << std::endl;
    std::cout << "Type 'Help' for info or 'Exit' to close." << std::endl;

    std::string input;
    while (true) {
        std::cout << ">> ";
        std::getline(std::cin, input);
        if (input.empty()) continue;

        if (input == "Exit") break;

        if (input == "Help") {
            std::cout << "Commands:\n  -pasm <file.ps> [-l lib.dll]\n  -pbuild <file.psrb> [--rpa] [mem_size]\n  <file.psrb/pra> [-l lib.dll]\n  Run\n  Exit\n";
            continue;
        }

        if (input == "Run") {
            std::cout << "Enter your code (type 'END' on a new line to finish):\n";
            std::string line, fullCode;
            while (std::getline(std::cin, line) && line != "END") {
                fullCode += line + "\n";
            }

            PassonCompiler compiler;
            compiler.compile(fullCode);
            std::vector<uint8_t> bytecode = compiler.get();

            PVM vm(bytecode, 100000);
            std::cout << "--- Execution Start ---" << std::endl;
            vm.run();
            std::cout << "\n--- Execution Finished ---" << std::endl;

            std::cout << "\nSave results?\n1. Original (.ps) + Compiled (.psrb)\n2. Only Compiled (.psrb)\n3. Only Original (.ps)\n4. Skip\n>> ";
            std::string choice;
            std::getline(std::cin, choice);

            if (choice == "1" || choice == "2" || choice == "3") {
                std::string savePath = openSaveDialog();
                if (!savePath.empty()) {
                    std::string base = savePath;
                    size_t dot = base.find_last_of(".");
                    if (dot != std::string::npos) base = base.substr(0, dot);

                    if (choice == "1" || choice == "3") {
                        std::ofstream f(base + ".ps");
                        f << fullCode;
                        f.close();
                    }
                    if (choice == "1" || choice == "2") {
                        std::ofstream f(base + ".psrb", std::ios::binary);
                        f.write((char*)bytecode.data(), bytecode.size());
                        f.close();
                    }
                    std::cout << "Saved to: " << base << ".*" << std::endl;
                }
            }
            continue;
        }

        std::stringstream ss(input);
        std::string arg;
        std::vector<std::string> fake_args = { "PIBR" };
        while (ss >> arg) fake_args.push_back(arg);

        std::vector<char*> c_args;
        for (auto& s : fake_args) c_args.push_back(s.data());

        if (processAction((int)c_args.size(), c_args.data()) != 0) {
            std::cout << "Unknown command or error." << std::endl;
        }
    }

    return 0;
}