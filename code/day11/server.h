#pragma once

#include <cstddef>

namespace net
{
// 将 Socket 设置为非阻塞模式。
bool setNonBlocking(int fd);

// 循环发送，直到全部数据发送完成。
bool sendAll(
    int fd,
    const char* data,
    std::size_t length);
} // namespace net

// 创建服务器并进入客户端处理循环。
int runServer(int port);