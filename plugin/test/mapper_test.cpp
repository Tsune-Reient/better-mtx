// What mapper_scan.cpp finds on this PC, and that it reacts to a mapper's process: mapper_test [name.exe that is running]
#include "../src/mapper_scan.h"
#include <cstdio>
static void Show(const char* what, const std::vector<std::string>& v) { std::printf("%s:", what); for (auto& s : v) std::printf(" [%s]", s.c_str()); std::printf("\n"); }
int main() {
    std::vector<std::string> idle;
    Show("at work", MapperScan({}, &idle));
    Show("open but idle", idle);
    Show("with Steam Input on a pad", MapperScan({true, false}));
    Show("with a Steam Controller", MapperScan({false, true}));
    std::printf("ViGEm bus has a pad: %d; a USB hub has a device (must be 1): %d; no such driver (must be 0): %d\n", MapperBusHasPads(L"ViGEmBus"), MapperBusHasPads(L"USBHUB3"), MapperBusHasPads(L"nosuchdriver"));
    std::printf("%s\n", MapperMessage({"DS4Windows", "DSX", "Steam Input"}).c_str());
}
