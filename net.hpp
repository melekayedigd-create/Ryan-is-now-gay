#pragma once
#include <string>
#include <vector>
#include <cstdint>

// Small line-based TCP client. Never blocks after connecting.
class Net {
    intptr_t m_sock = -1;
    std::string m_in, m_out;
public:
    ~Net() { close(); }
    bool open(std::string const& ip, int port);
    bool connected() const { return m_sock != -1; }
    void send(std::string const& line);
    std::vector<std::string> poll();
    void close();
};
