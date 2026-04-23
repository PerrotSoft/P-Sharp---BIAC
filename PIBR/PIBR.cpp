#include <iostream>
#include <vector>
#include <string>
#include <map>
#include <cmath>
#include <windows.h>
#include <memory>
#include <sstream>
#include <cstring>
#include <algorithm>

enum VarType { T_NULL, T_INT, T_FLOAT, T_STR, T_PTR, T_ARR };

struct Cell {
    VarType type = T_NULL;
    int64_t v_int = 0;
    double v_float = 0.0;
    std::string v_str = "";
    void* v_ptr = nullptr;
    std::vector<Cell>* v_arr = nullptr;
    bool is_dyn = false;
};

class PVM;

class IPlugin {
public:
    virtual ~IPlugin() = default;
    virtual std::string getName() = 0;
    virtual void execute(uint32_t cmd, uint32_t start_cell, PVM* vm) = 0;
};

typedef IPlugin* (*CreatePluginFunc)();

class PVM {
public:
    std::vector<uint8_t> code;
    std::vector<Cell> cells;  
    uint32_t pc = 0;
    uint32_t sp;
    bool running = true;
    std::map<uint32_t, uint32_t> func_table;
    std::map<std::string, std::shared_ptr<IPlugin>> plugins;
    std::vector<HMODULE> loaded_dlls;

    PVM(const std::vector<uint8_t>& bc, size_t mem_size = 65536) : code(bc) {
        cells.resize(mem_size);
        sp = mem_size - 1;
    }

    ~PVM() {
        for (auto& cell : cells) {
            if (cell.type == T_ARR && cell.v_arr != nullptr && cell.is_dyn) {
                delete cell.v_arr;
            }
        }
        for (HMODULE h : loaded_dlls) FreeLibrary(h);
    }

    void loadPlugin(std::shared_ptr<IPlugin> p) { plugins[p->getName()] = p; }

    void loadDLL(const std::string& path) {
        HMODULE hMod = LoadLibraryA(path.c_str());
        if (hMod) {
            CreatePluginFunc create = (CreatePluginFunc)GetProcAddress(hMod, "CreatePlugin");
            if (create) {
                std::shared_ptr<IPlugin> p(create());
                plugins[p->getName()] = p;
                loaded_dlls.push_back(hMod);
            }
        }
    }

    uint32_t read32() { uint32_t v = *(uint32_t*)&code[pc]; pc += 4; return v; }
    int64_t read64() { int64_t v = *(int64_t*)&code[pc]; pc += 8; return v; }
    double read_dbl() { double v = *(double*)&code[pc]; pc += 8; return v; }

    void step() {
        // std::cout << "PC: " << pc << " OP: " << (int)code[pc] << std::endl;

        if (pc >= code.size()) { running = false; return; }
        uint8_t op = code[pc++];

        switch (op) {
            // 0x00 - 0x0F: SYSTEM & FLOW
        case 0x00: running = false; break;
        case 0x01: break; // NOP
        case 0x02: pc = read32(); break; // JMP
        case 0x03: { uint32_t c = read32(), t = read32(); if (cells[c].v_int == 0) pc = t; break; } // JZ
        case 0x04: { uint32_t c = read32(), t = read32(); if (cells[c].v_int != 0) pc = t; break; } // JNZ
        case 0x05: { uint32_t t = read32(); cells[--sp].v_int = pc; cells[sp].type = T_INT; pc = t; break; } // CALL
        case 0x06: { pc = (uint32_t)cells[sp++].v_int; break; } // RET
        case 0x07: { cells[--sp] = cells[read32()]; break; } // PUSH
        case 0x08: { cells[read32()] = cells[sp++]; break; } // POP
        case 0x09: { cells[sp - 1] = cells[sp]; sp--; break; } // DUP

                 // 0x10 - 0x1F: INT MATH
        case 0x10: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int + cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x11: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int - cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x12: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int * cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x13: { uint32_t r = read32(), a = read32(), b = read32(); if (cells[b].v_int) cells[r].v_int = cells[a].v_int / cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x14: { uint32_t r = read32(), a = read32(), b = read32(); if (cells[b].v_int) cells[r].v_int = cells[a].v_int % cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x15: { cells[read32()].v_int++; break; } // INC
        case 0x16: { cells[read32()].v_int--; break; } // DEC
        case 0x17: { uint32_t r = read32(), a = read32(); cells[r].v_int = -cells[a].v_int; cells[r].type = T_INT; break; } // NEG

                 // 0x20 - 0x2F: FLOAT MATH
        case 0x20: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_float = cells[a].v_float + cells[b].v_float; cells[r].type = T_FLOAT; break; }
        case 0x21: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_float = cells[a].v_float - cells[b].v_float; cells[r].type = T_FLOAT; break; }
        case 0x22: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_float = cells[a].v_float * cells[b].v_float; cells[r].type = T_FLOAT; break; }
        case 0x23: { uint32_t r = read32(), a = read32(), b = read32(); if (cells[b].v_float != 0) cells[r].v_float = cells[a].v_float / cells[b].v_float; cells[r].type = T_FLOAT; break; }
        case 0x24: { uint32_t r = read32(), a = read32(); cells[r].v_float = -cells[a].v_float; cells[r].type = T_FLOAT; break; }

                 // 0x30 - 0x3F: LOGIC & BITWISE
        case 0x30: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int & cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x31: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int | cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x32: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int ^ cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x33: { uint32_t r = read32(), a = read32(); cells[r].v_int = ~cells[a].v_int; cells[r].type = T_INT; break; }
        case 0x34: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int << cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x35: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = cells[a].v_int >> cells[b].v_int; cells[r].type = T_INT; break; }
        case 0x36: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = (cells[a].v_int == cells[b].v_int); cells[r].type = T_INT; break; }
        case 0x37: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = (cells[a].v_int > cells[b].v_int); cells[r].type = T_INT; break; }
        case 0x38: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = (cells[a].v_int < cells[b].v_int); cells[r].type = T_INT; break; }

                 // 0x40 - 0x4F: VARS & CASTS
        case 0x40: { uint32_t r = read32(); cells[r].v_int = read64(); cells[r].type = T_INT; break; }
        case 0x41: { uint32_t r = read32(); cells[r].v_float = read_dbl(); cells[r].type = T_FLOAT; break; }
        case 0x42: { uint32_t r = read32(), len = read32(); cells[r].v_str = std::string((char*)&code[pc], len); pc += len; cells[r].type = T_STR; break; }
        case 0x43: { uint32_t d = read32(), s = read32(); cells[d] = cells[s]; break; } // MOV
        case 0x44: { uint32_t a = read32(), b = read32(); Cell t = cells[a]; cells[a] = cells[b]; cells[b] = t; break; } // SWAP
        case 0x45: { uint32_t r = read32(); if (cells[r].type == T_STR) { cells[r].v_int = std::stoll(cells[r].v_str); cells[r].type = T_INT; } break; } // TO_INT
        case 0x46: { uint32_t r = read32(); if (cells[r].type == T_INT) { cells[r].v_str = std::to_string(cells[r].v_int); cells[r].type = T_STR; } break; } // TO_STR
        case 0x47: { uint32_t r = read32(), s = read32(); cells[r].v_int = cells[s].type; cells[r].type = T_INT; break; } // TYPEOF

                 // 0x50 - 0x5F: I/O & STRINGS
        case 0x50: {
            uint32_t r = read32();
            if (cells[r].type == T_INT) std::cout << cells[r].v_int;
            else if (cells[r].type == T_STR) std::cout << cells[r].v_str;
            else if (cells[r].type == T_FLOAT) std::cout << cells[r].v_float;
            std::cout.flush(); // ВОТ ЭТО ДОБАВЬ, чтобы текст сразу летел в консоль
            break;
        }
        case 0x51: { std::cout << std::endl; break; }
        case 0x52: { uint32_t r = read32(); std::cin >> cells[r].v_str; cells[r].type = T_STR; break; }
        case 0x53: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_str = cells[a].v_str + cells[b].v_str; cells[r].type = T_STR; break; } // CONCAT
        case 0x54: { uint32_t r = read32(), a = read32(); cells[r].v_int = cells[a].v_str.length(); cells[r].type = T_INT; break; } // STRLEN
        case 0x55: { uint32_t r = read32(), a = read32(), b = read32(); cells[r].v_int = (cells[a].v_str == cells[b].v_str); cells[r].type = T_INT; break; } // STRCMP

                 // 0x60 - 0x6F: ARRAYS & MEMORY
        case 0x60: { uint32_t r = read32(), sz = read32(); cells[r].v_arr = new std::vector<Cell>(cells[sz].v_int); cells[r].type = T_ARR; cells[r].is_dyn = true; break; }
        case 0x61: { uint32_t arr = read32(), idx = read32(), val = read32(); if (cells[arr].type == T_ARR) (*cells[arr].v_arr)[cells[idx].v_int] = cells[val]; break; }
        case 0x62: { uint32_t r = read32(), arr = read32(), idx = read32(); if (cells[arr].type == T_ARR) cells[r] = (*cells[arr].v_arr)[cells[idx].v_int]; break; }
        case 0x63: { uint32_t r = read32(), sz = read32(); cells[r].v_ptr = VirtualAlloc(NULL, cells[sz].v_int, MEM_COMMIT, PAGE_READWRITE); cells[r].type = T_PTR; break; }
        case 0x64: { uint32_t r = read32(); if (cells[r].v_ptr) VirtualFree(cells[r].v_ptr, 0, MEM_RELEASE); cells[r].v_ptr = nullptr; break; }

                 // 0x70 - 0x7F: PLUGINS
        case 0x70: {
            uint8_t len = code[pc++]; std::string name((char*)&code[pc], len); pc += len;
            uint32_t cmd = read32(); uint32_t sc = read32();
            if (plugins.count(name)) plugins[name]->execute(cmd, sc, this); break;
        }
        case 0x71: { // DEF_FUNC id, address, size
            uint32_t id = read32();
            uint32_t addr = read32();
            func_table[id] = addr;
            break;
        }
        case 0x72: { // CALL_FUNC id
            uint32_t id = read32();
            if (func_table.count(id)) {
                cells[--sp].v_int = pc; // Сохраняем адрес возврата
                cells[sp].type = T_INT;
                pc = func_table[id];
            }
            break;
        }
        default: break;
        }
    }

    void run() { while (running) step(); }
};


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
            emit(0x06); // RET (инструкция возврата)
        }
        if (token == "var") {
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
        else if (token == "cmp") {
            std::string a, op_sign, b, arrow, res;
            iss >> a >> op_sign >> b >> arrow >> res;
            if (op_sign == "==") emit(0x55);
            else if (op_sign == ">") emit(0x37);
            else if (op_sign == "<") emit(0x38);

            emit32(getVar(res)); emit32(getVar(a)); emit32(getVar(b));
        }
        else if (token == "if") {
            std::string res_var, go_token, label_name;
            iss >> res_var >> go_token >> label_name;
            emit(0x04);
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
        else if (token == "add") {
            std::string a, b, res; iss >> a >> b >> res;
            emit(0x10); emit32(getVar(res)); emit32(getVar(a)); emit32(getVar(b));
        }
        else if (token == "print") {
            std::string name; iss >> name;
            emit(0x50); emit32(getVar(name));
            emit(0x51);
        }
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
        else if (token == "input") {
            std::string name; iss >> name;
            emit(0x52); emit32(getVar(name));
        }
        else if (token == "typeof") {
            std::string res, target; iss >> res >> target;
            emit(0x47); emit32(getVar(res)); emit32(getVar(target));
        }
    }

    void compile(const std::string& source) {
        std::istringstream stream(source);
        std::string line;
        while (std::getline(stream, line)) {
            compileLine(line);
        }

        for (auto const& [pos, name] : pending_jumps) {
            if (labels.count(name)) {
                uint32_t addr = labels[name];
                std::memcpy(&bin[pos], &addr, 4);
            }
        }
        emit(0x00); 
    }

    std::vector<uint8_t> get() { return bin; }
};

class SysPlugin : public IPlugin {
public:
    std::string getName() override { return "Sys"; }
    void execute(uint32_t cmd, uint32_t start_cell, PVM* vm) override {
        if (cmd == 1) {
            system("cls");
        }
        else if (cmd == 2) {
            vm->cells[start_cell].v_int = GetTickCount64();
            vm->cells[start_cell].type = T_INT;
        }
    }
};

int main() {
    std::string source_code =
        "# Отрисовка интерфейса\n"
        "var line = \"=======================\"\n"
        "var title = \"|  PARROT CALCULATOR  |\"\n"
        "var board = \"| [7] [8] [9] [ / ] |\\n| [4] [5] [6] [ * ] |\\n| [1] [2] [3] [ - ] |\\n| [0] [.] [C] [ + ] |\"\n"
        "print line\n"
        "print title\n"
        "print line\n"
        "print board\n"
        "print line\n"
        "\n"
        "var prompt1 = \"Enter first number (or 'test'): \"\n"
        "var prompt2 = \"Enter second number: \"\n"
        "var res_msg = \"Result: \"\n"
        "var type_msg = \"Data Type ID: \"\n"
        "\n"
        "print prompt1\n"
        "var val1 = \"\"\n"
        "input val1\n"
        "\n"
        "# Проверка на команду 'test'\n"
        "var cmd_test = \"test\"\n"
        "var is_test = 0\n"
        "cmp val1 == cmd_test -> is_test\n"
        "if is_test goto run_test\n"
        "\n"
        "# Обычный режим калькулятора\n"
        "print prompt2\n"
        "var val2 = \"\"\n"
        "input val2\n"
        "\n"
        "# Превращаем ввод в числа для расчета\n"
        "cast val1 int\n"
        "cast val2 int\n"
        "\n"
        "var sum = 0\n"
        "add val1 val2 sum\n"
        "print res_msg\n"
        "print sum\n"
        "goto exit\n"
        "\n"
        "# Блок тестирования типов\n"
        ":run_test\n"
        "var test_header = \"--- STARTING SYSTEM TEST ---\"\n"
        "print test_header\n"
        "\n"
        "var t_int = 100\n"
        "var t_str = \"Hello\"\n"
        "var type_res = 0\n"
        "\n"
        "typeof type_res t_int\n"
        "print t_int\n"
        "print type_msg\n"
        "print type_res\n"
        "\n"
        "typeof type_res t_str\n"
        "print t_str\n"
        "print type_msg\n"
        "print type_res\n"
        "\n"
        "var test_done = \"--- TEST COMPLETE ---\"\n"
        "print test_done\n"
        "\n"
        ":exit\n"
        "var bye = \"Exiting ParrotCalc...\"\n"
        "print bye\n";

    PassonCompiler compiler;
    compiler.compile(source_code);

    std::cout << "--- Compiling Passon Script ---" << std::endl;
    PVM vm(compiler.get(), 100); // Выделяем 100 000 ячеек в куче (Нет Stack Overflow)

    // Загрузка встроенного плагина
    vm.loadPlugin(std::make_shared<SysPlugin>());

    // Пример загрузки DLL (расскоментируй, если есть test_plugin.dll)
    // vm.loadDLL("test_plugin.dll");

    std::cout << "--- Running PVM ---" << std::endl;
    vm.run();

    return 0;
}