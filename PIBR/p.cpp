#include "PRAC.hpp"
#include <iostream>
#include <string>

class MyPlugin : public IPlugin {
public:
    std::string getName() override {
        return "MyMath";
    }

    // Сигнатура ДОЛЖНА совпадать с PRAC.hpp: там PVM*, а не void*
    void execute(uint32_t cmd, uint32_t sc, PVM* vm) override {
        if (cmd == 1) {
            std::cout << "[Native Plugin] Hello! Working with cell: " << sc << std::endl;

            // Теперь можно напрямую обращаться к vm, так как типы совпадают
            if (vm && sc < vm->cells.size()) {
                if (vm->cells[sc].type == T_INT) {
                    std::cout << "Original value: " << vm->cells[sc].v_int << std::endl;
                    vm->cells[sc].v_int *= 2; // Например, удваиваем
                    std::cout << "New value: " << vm->cells[sc].v_int << std::endl;
                }
            }
        }
    }
};

extern "C" {
#ifdef _WIN32
    __declspec(dllexport) IPlugin* create_plugin() {
#else
    IPlugin* create_plugin() { // В Linux все функции по умолчанию экспортируются при -shared
#endif
        return new MyPlugin();
    }
    }