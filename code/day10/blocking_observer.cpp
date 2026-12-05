#include <arpa/inet.h>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
bool sendAll(int fd, const char* data, std::size_t length)
{
    std::size_t sent = 0;

    while (sent < length)
    {
        ssize_t n = send(
            fd,
            data + sent,
            length - sent,
            MSG_NOSIGNAL);

        if (n > 0)
        {
            sent += static_cast<std::size_t>(n);
            continue;
        }

        if (n == -1 && errno == EINTR)
        {
            continue;
        }

        std::perror("send");
        return false;
    }

    return true;
}
} // namespace

int main()
{
    constexpr int kPort = 9006;

    int listenfd = socket(AF_INET, SOCK_STREAM, 0);

    if (listenfd == -1)
    {
        std::perror("socket");
        return 1;
    }

    int reuse = 1;

    if (setsockopt(
            listenfd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &reuse,
            sizeof(reuse)) == -1)
    {
        std::perror("setsockopt");
        close(listenfd);
        return 1;
    }

    sockaddr_in serverAddress{};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_addr.s_addr = INADDR_ANY;
    serverAddress.sin_port = htons(kPort);

    if (bind(
            listenfd,
            reinterpret_cast<sockaddr*>(&serverAddress),
            sizeof(serverAddress)) == -1)
    {
        std::perror("bind");
        close(listenfd);
        return 1;
    }

    if (listen(listenfd, 5) == -1)
    {
        std::perror("listen");
        close(listenfd);
        return 1;
    }

    std::cout << "listenfd = " << listenfd << std::endl;
    std::cout << "server listening on port " << kPort << std::endl;

    while (true)
    {
        sockaddr_in clientAddress{};
        socklen_t clientLength = sizeof(clientAddress);

        int connfd = accept(
            listenfd,
            reinterpret_cast<sockaddr*>(&clientAddress),
            &clientLength);

        if (connfd == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            std::perror("accept");
            break;
        }

        char clientIp[INET_ADDRSTRLEN]{};

        inet_ntop(
            AF_INET,
            &clientAddress.sin_addr,
            clientIp,
            sizeof(clientIp));

        std::cout << "accepted, connfd = " << connfd << std::endl;
        std::cout << "client connected: "
                  << clientIp << ":"
                  << ntohs(clientAddress.sin_port)
                  << std::endl;

        char buffer[1024];

        while (true)
        {
            ssize_t n = recv(
                connfd,
                buffer,
                sizeof(buffer),
                0);

            std::cout << "recv returned " << n;

            if (n > 0)
            {
                std::cout << ", received "
                          << n << " bytes" << std::endl;

                if (!sendAll(
                        connfd,
                        buffer,
                        static_cast<std::size_t>(n)))
                {
                    break;
                }

                continue;
            }

            if (n == 0)
            {
                std::cout << ", client closed connection" << std::endl;
                break;
            }

            if (errno == EINTR)
            {
                std::cout << ", interrupted, retrying" << std::endl;
                continue;
            }

            std::cout << ", recv error: "
                      << std::strerror(errno) << std::endl;
            break;
        }

        std::cout << "closing connfd = " << connfd << std::endl;
        close(connfd);
        std::cout << "waiting for next client..." << std::endl;
    }

    close(listenfd);
    return 0;
}