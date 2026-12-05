#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

int main()
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd == -1)
    {
        std::cerr << "socket failed: "
                  << std::strerror(errno) << '\n';
        return 1;
    }

    std::cout << "socket created, fd = " << fd << '\n';

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(9006);

    std::cout << "host port: " << 9006 << '\n';
    std::cout << "network port: " << address.sin_port << '\n';

    if (close(fd) == -1)
    {
        std::perror("close");
        return 1;
    }

    std::cout << "socket closed\n";
    return 0;
}