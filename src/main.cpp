#define _POSIX_C_SOURCE 200809L

#include <iostream>
#include <sys/types.h>
#include <sys/utsname.h>
#include <unistd.h>

int main()
{
    std::cout << "================================\n";
    std::cout << " PULSE 0.1\n";
    std::cout << " Real-Time Systems Laboratory\n";
    std::cout << "================================\n\n";

    struct utsname systemInfo {};

    if (uname(&systemInfo) != 0)
    {
        std::cerr << "Failed to retrieve system information.\n";
        return 1;
    }

    std::cout << "Operating system: " << systemInfo.sysname << '\n';
    std::cout << "OS release:       " << systemInfo.release << '\n';
    std::cout << "Architecture:     " << systemInfo.machine << '\n';
    std::cout << "Hostname:         " << systemInfo.nodename << '\n';
    std::cout << "Process ID:       " << getpid() << '\n';

    std::cout << "\n[OK] Pulse native engine initialized.\n";

    return 0;
}