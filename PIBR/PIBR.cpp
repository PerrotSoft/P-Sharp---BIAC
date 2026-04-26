#include "PRAC.hpp" // Включаем определения из PRAC.hpp
#include <chrono>   // Для кроссплатформенного замера времени#include <map>
#include <set>
#include <unordered_set>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

// Структура для 2-й степени компиляции
struct Statement {
    std::string opcode;
    std::vector<std::string> args;
    std::string original_line;
};

class PassonCompiler {
    std::vector<uint8_t> bin;
    std::map<std::string, uint32_t> vars;
    std::map<std::string, uint32_t> labels;
    std::map<uint32_t, std::string> pending_jumps;
    std::map<std::string, uint32_t> func_names;
    std::unordered_set<std::string> included_files;
    std::map<std::string, std::string> defines;
    uint32_t next_var = 0;
    uint32_t next_func_id = 1;

    uint32_t getVar(const std::string& name) {
        if (vars.find(name) == vars.end()) vars[name] = next_var++;
        return vars[name];
    }

    // --- 1 СТЕПЕНЬ: Предкомпиляция ---
    std::string preprocess(const std::string& source) {
        std::istringstream stream(source);
        std::string line, processed;
        while (std::getline(stream, line)) {
            std::istringstream iss(line);
            std::string token;
            iss >> token;

            if (token == "pragma") continue;
            if (token == "include") {
                std::string path; iss >> path;
                if (!path.empty() && path.front() == '"') path = path.substr(1, path.size() - 2);
                if (included_files.find(path) == included_files.end()) {
                    included_files.insert(path);
                    std::ifstream f(path);
                    if (f) {
                        std::stringstream buf; buf << f.rdbuf();
                        processed += preprocess(buf.str()) + "\n";
                    }
                }
                continue;
            }
            if (token == "define") {
                std::string name, val; iss >> name >> val;
                defines[name] = val;
                continue;
            }

            std::string replaced = line;
            for (auto const& def : defines) {
                size_t pos = 0;
                while ((pos = replaced.find(def.first, pos)) != std::string::npos) {
                    bool left_ok = (pos == 0 || !isalnum(replaced[pos - 1]));
                    bool right_ok = (pos + def.first.length() == replaced.length() || !isalnum(replaced[pos + def.first.length()]));
                    if (left_ok && right_ok) {
                        replaced.replace(pos, def.first.length(), def.second);
                        pos += def.second.length();
                    }
                    else pos += def.first.length();
                }
            }
            processed += replaced + "\n";
        }
        return processed;
    }

public:
    void emit(uint8_t b) { bin.push_back(b); }
    void emit32(uint32_t v) { uint8_t* p = (uint8_t*)&v; for (int i = 0; i < 4; i++) bin.push_back(p[i]); }
    void emit64(int64_t v) { uint8_t* p = (uint8_t*)&v; for (int i = 0; i < 8; i++) bin.push_back(p[i]); }

    // --- 3 СТЕПЕНЬ: Генерация байт-кода ---
    void compileStatement(const Statement& stmt) {
        std::string token = stmt.opcode;
        auto args = stmt.args;

        if (token[0] == ':') {
            labels[token.substr(1)] = (uint32_t)bin.size();
            return;
        }

        if (token == "func") {
            std::string fName = args[0];
            if (func_names.find(fName) == func_names.end()) func_names[fName] = next_func_id++;
            emit(0x71); emit32(func_names[fName]);
            uint32_t patch_addr = bin.size();
            emit32(0);
            labels[fName] = bin.size();
            uint32_t start_pc = bin.size();
            std::memcpy(&bin[patch_addr], &start_pc, 4);
        }
        else if (token == "call") {
            std::string fName = args[0];
            emit(0x72);
            if (func_names.find(fName) == func_names.end()) func_names[fName] = next_func_id++;
            emit32(func_names[fName]);
        }
        else if (token == "endfunc") { emit(0x06);}
        else if (token == "goto") {
            std::string label_name = args[0];
            emit(0x02);
            pending_jumps[(uint32_t)bin.size()] = label_name;
            emit32(0);
        }
        else if (token == "if") {
            std::string res_var = args[0];
            std::string label_name = args[2];
            emit(0x04);
            emit32(getVar(res_var));
            pending_jumps[(uint32_t)bin.size()] = label_name;
            emit32(0);
        }
        else if (token == "var") {
            std::string name = args[0];
            std::string val = stmt.original_line.substr(stmt.original_line.find("=") + 1);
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
        else if (token == "cmp") { emit(args[1] == "==" ? 0x36 : (args[1] == ">" ? 0x37 : 0x38)); emit32(getVar(args[4])); emit32(getVar(args[0])); emit32(getVar(args[2])); }
        else if (token == "add") { emit(0x10); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "sub") { emit(0x11); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "mul") { emit(0x12); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "div") { emit(0x13); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "mod") { emit(0x14); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "inc") { emit(0x15); emit32(getVar(args[0])); }
        else if (token == "dec") { emit(0x16); emit32(getVar(args[0])); }
        else if (token == "neg") { emit(0x17); emit32(getVar(args[1])); emit32(getVar(args[0])); }
        else if (token == "fadd") { emit(0x20); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "fsub") { emit(0x21); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "fmul") { emit(0x22); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "fdiv") { emit(0x23); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "band") { emit(0x30); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "bor") { emit(0x31); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "bxor") { emit(0x32); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "bnot") { emit(0x33); emit32(getVar(args[1])); emit32(getVar(args[0])); }
        else if (token == "shl") { emit(0x34); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "shr") { emit(0x35); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "mov") { emit(0x43); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "swap") { emit(0x44); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "clear") { emit(0x48); emit32(getVar(args[0])); }
        else if (token == "print") { emit(0x50); emit32(getVar(args[0])); emit(0x51); }
        else if (token == "print_inline") { emit(0x50); emit32(getVar(args[0])); }
        else if (token == "input") { emit(0x52); emit32(getVar(args[0])); }
        else if (token == "concat") { emit(0x53); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "strlen") { emit(0x54); emit32(getVar(args[1])); emit32(getVar(args[0])); }
        else if (token == "strcmp") { emit(0x55); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "system") { emit(0x60); emit32(getVar(args[0])); }
        else if (token == "get_info") { emit(0x61); emit32(getVar(args[0])); }
        else if (token == "arr_get") { emit(0x62); emit32(getVar(args[2])); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "malloc") { emit(0x63); emit32(getVar(args[1])); emit32(getVar(args[0])); }
        else if (token == "free") { emit(0x64); emit32(getVar(args[0])); }
        else if (token == "plugin") {
            std::string pName = args[0];
            emit(0x70); emit((uint8_t)pName.length());
            for (char c : pName) emit(c);
            emit32(std::stoi(args[1])); emit32(getVar(args[2]));
        }
        else if (token == "cast") { emit(args[1] == "int" ? 0x45 : 0x46); emit32(getVar(args[0])); }
        else if (token == "typeof") { emit(0x47); emit32(getVar(args[0])); emit32(getVar(args[1])); }
        else if (token == "import") {
            std::string libName = args[0];
            emit(0x73); emit((uint8_t)libName.length());
            for (char c : libName) emit(c);
        }
    }

    void compile(const std::string& source, int opt_level = 0) {
        labels.clear();
        pending_jumps.clear();
        vars.clear();
        bin.clear();
        next_var = 0;
        std::string clean_source = preprocess(source);

        // --- 2 СТЕПЕНЬ: Разметка и Оптимизация ---
        std::vector<Statement> ir;
        std::istringstream ss(clean_source);
        std::string line;

        std::set<std::string> used_funcs;
        std::map<std::string, int> last_usage;

        while (std::getline(ss, line)) {
            std::istringstream iss(line);
            std::string token;
            iss >> token;
            if (token.empty() || token[0] == '#') continue;

            Statement stmt;
            stmt.opcode = token;
            stmt.original_line = line;

            std::string arg;
            while (iss >> arg) {
                // ИСПРАВЛЕНИЕ: удаляем двоеточие из goto :label
                if ((token == "goto" || token == "if") && arg[0] == ':') {
                    arg = arg.substr(1);
                }
                stmt.args.push_back(arg);

                if (opt_level >= 1 && isalpha(arg[0]) && arg != "int" && arg != "str" && arg != "float") {
                    last_usage[arg] = ir.size();
                }
            }
            if (token == "call" && opt_level >= 2 && !stmt.args.empty()) used_funcs.insert(stmt.args[0]);
            ir.push_back(stmt);
        }

        std::vector<Statement> opt_ir;
        bool skip_func = false;

        for (size_t i = 0; i < ir.size(); ++i) {
            auto& stmt = ir[i];

            if (stmt.opcode == "func" && opt_level >= 2) {
                if (!stmt.args.empty() && stmt.args[0] != "main" && used_funcs.find(stmt.args[0]) == used_funcs.end()) {
                    skip_func = true; continue;
                }
            }
            if (stmt.opcode == "endfunc" && skip_func) { skip_func = false; continue; }
            if (skip_func) continue;

            opt_ir.push_back(stmt);

            if (opt_level >= 1) {
                for (const auto& arg : stmt.args) {
                    if (last_usage[arg] == i && vars.find(arg) != vars.end()) {
                        Statement clr; clr.opcode = "clear"; clr.args.push_back(arg);
                        opt_ir.push_back(clr);
                    }
                }
            }
        }

        // --- 3 СТЕПЕНЬ: Компиляция в байт-код ---
        for (const auto& stmt : opt_ir) {
            compileStatement(stmt);
        }

        // BACKPATCHING: Финализация адресов
        for (auto const& [pos, name] : pending_jumps) {
            if (labels.count(name)) {
                uint32_t addr = labels[name];
                std::memcpy(&bin[pos], &addr, 4);
            }
            else {
                std::cerr << "Warning: Label not found -> " << name << ". Jumping to HALT to prevent loop.\n";
                uint32_t halt_addr = bin.size();
                std::memcpy(&bin[pos], &halt_addr, 4);
            }
        }
        emit(0x00); // Конец программы (HALT)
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
    return GetConsoleWindow() != NULL;
#elif defined(__ANDROID__)
    return false;
#else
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
    char buffer[128];
    std::string result = "";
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
        int opt_level = 0;
        for (int i = 1; i < argc; i++) {
            std::string arg = argv[i];
            if (arg == "-O" && i + 1 < argc) {
                opt_level = std::stoi(argv[i + 1]);
            }
        }
        std::stringstream buffer;
        buffer << infile.rdbuf();

        PassonCompiler compiler;
        compiler.compile(buffer.str(), opt_level);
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