#include "server.h"

#include <arpa/inet.h>    // htons()
#include <cerrno>         // errno、EAGAIN、EINTR、ETIMEDOUT
#include <chrono>         // std::chrono::milliseconds
#include <cstdint>        // std::uint16_t
#include <cstdio>         // perror()、fprintf()
#include <fcntl.h>        // fcntl()、F_GETFL、F_SETFL、O_NONBLOCK
#include <iostream>       // std::cout
#include <netinet/in.h>   // sockaddr_in、INADDR_ANY
#include <poll.h>         // pollfd、poll()、POLLOUT
#include <sys/socket.h>   // socket、bind、listen、accept、recv、send
#include <thread>         // sleep_for()
#include <unistd.h>       // close()
#include <vector>         // std::vector

namespace
{
struct ClientState
{
    int fd;
    bool idleNotified;
};
} // namespace

namespace net
{
bool setNonBlocking(int fd)
{
    // 先读取原标志，避免覆盖其他文件状态标志。
    int flags = fcntl(fd, F_GETFL, 0);

    if (flags == -1)
    {
        std::perror("fcntl F_GETFL");
        return false;
    }

    // 在原标志基础上增加 O_NONBLOCK。
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1)
    {
        std::perror("fcntl F_SETFL");
        return false;
    }

    return true;
}

bool sendAll(
    int fd,
    const char* data,
    std::size_t length)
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

        if (n == -1 &&
            (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            // 非阻塞发送缓冲区暂时满，等待可写。
            // 正式服务器应使用发送缓冲区和 EPOLLOUT。
            pollfd pfd{};
            pfd.fd = fd;
            pfd.events = POLLOUT;

            int ready = poll(&pfd, 1, 500);

            if (ready > 0)
            {
                continue;
            }

            if (ready == 0)
            {
                errno = ETIMEDOUT;
                std::perror("send: poll timeout");
                return false;
            }

            if (errno == EINTR)
            {
                continue;
            }

            std::perror("poll");
            return false;
        }

        if (n == 0)
        {
            std::fprintf(stderr, "send returned 0\n");
            return false;
        }

        std::perror("send");
        return false;
    }

    return true;
}
} // namespace net

int runServer(int port)
{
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
    serverAddress.sin_port =
        htons(static_cast<std::uint16_t>(port));

    if (bind(
            listenfd,
            reinterpret_cast<sockaddr*>(&serverAddress),
            sizeof(serverAddress)) == -1)
    {
        std::perror("bind");
        close(listenfd);
        return 1;
    }

    if (listen(listenfd, 128) == -1)
    {
        std::perror("listen");
        close(listenfd);
        return 1;
    }

    // listenfd 非阻塞后，没有新连接时 accept 不再阻塞。
    if (!net::setNonBlocking(listenfd))
    {
        close(listenfd);
        return 1;
    }

    std::cout << "listenfd = " << listenfd
              << ", O_NONBLOCK enabled\n";

    std::cout << "server listening on port "
              << port << '\n';

    std::vector<ClientState> clients;
    bool acceptIdlePrinted = false;

    while (true)
    {
        bool acceptedAny = false;

        // 一次性接受当前所有已经完成握手的连接。
        while (true)
        {
            int connfd = accept(listenfd, nullptr, nullptr);

            if (connfd == -1)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    break;
                }

                std::perror("accept");

                for (const ClientState& client : clients)
                {
                    close(client.fd);
                }

                close(listenfd);
                return 1;
            }

            // accept 得到的新 fd 也要单独设置非阻塞。
            if (!net::setNonBlocking(connfd))
            {
                close(connfd);
                continue;
            }

            clients.push_back(ClientState{connfd, false});
            acceptedAny = true;
            acceptIdlePrinted = false;

            std::cout << "accepted, connfd = "
                      << connfd << '\n';
        }

        if (!acceptedAny &&
            clients.empty() &&
            !acceptIdlePrinted)
        {
            std::cout
                << "accept -> EAGAIN (当前没有新连接)\n";

            acceptIdlePrinted = true;
        }

        // 依次检查所有客户端。
        std::size_t i = 0;

        while (i < clients.size())
        {
            int connfd = clients[i].fd;
            bool keepConnection = true;
            char buffer[1024];

            // 对当前客户端持续读取，直到 EAGAIN。
            while (true)
            {
                ssize_t n = recv(
                    connfd,
                    buffer,
                    sizeof(buffer),
                    0);

                if (n > 0)
                {
                    clients[i].idleNotified = false;

                    std::cout << "[connfd " << connfd
                              << "] recv = " << n
                              << " bytes\n";

                    if (!net::sendAll(
                            connfd,
                            buffer,
                            static_cast<std::size_t>(n)))
                    {
                        keepConnection = false;
                        break;
                    }

                    continue;
                }

                if (n == 0)
                {
                    std::cout << "[connfd " << connfd
                              << "] recv = 0, client closed\n";

                    keepConnection = false;
                    break;
                }

                if (errno == EINTR)
                {
                    continue;
                }

                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    if (!clients[i].idleNotified)
                    {
                        std::cout << "[connfd " << connfd
                                  << "] recv -> EAGAIN"
                                  << " (暂时没有数据)\n";

                        clients[i].idleNotified = true;
                    }

                    break;
                }

                std::perror("recv");
                keepConnection = false;
                break;
            }

            if (!keepConnection)
            {
                close(connfd);

                std::cout << "closed connfd = "
                          << connfd << '\n';

                clients.erase(clients.begin() + i);
            }
            else
            {
                ++i;
            }
        }

        // 实验用降速，避免轮询占用大量 CPU。
        // 正式方案应使用 epoll 等待事件。
        std::this_thread::sleep_for(
            std::chrono::milliseconds(100));
    }

    return 0;
}