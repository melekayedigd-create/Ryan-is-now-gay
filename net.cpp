#include "net.hpp"
#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <winsock2.h>
  #include <ws2tcpip.h>
  static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
  static void closeSock(SOCKET s) { closesocket(s); }
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <sys/socket.h>
  #include <sys/select.h>
  #include <fcntl.h>
  #include <unistd.h>
  #include <cerrno>
  using SOCKET = int;
  static bool wouldBlock() { return errno == EWOULDBLOCK || errno == EAGAIN; }
  static void closeSock(SOCKET s) { ::close(s); }
#endif
#ifndef MSG_NOSIGNAL
  #define MSG_NOSIGNAL 0
#endif

bool Net::open(std::string const& ip, int port) {
    close();
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (static_cast<intptr_t>(s) == -1) return false;
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    ::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    fd_set w;
    FD_ZERO(&w);
    FD_SET(s, &w);
    timeval tv{2, 0};
    int err = 0;
    socklen_t len = sizeof(err);
    if (select(static_cast<int>(s) + 1, nullptr, &w, nullptr, &tv) <= 0 ||
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) != 0 || err) {
        closeSock(s);
        return false;
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&one), sizeof(one));
    m_sock = static_cast<intptr_t>(s);
    return true;
}

void Net::send(std::string const& line) {
    if (!connected()) return;
    m_out += line + "\n";
    auto n = ::send(static_cast<SOCKET>(m_sock), m_out.data(), static_cast<int>(m_out.size()), MSG_NOSIGNAL);
    if (n > 0) m_out.erase(0, n);
    else if (n < 0 && !wouldBlock()) close();
}

std::vector<std::string> Net::poll() {
    std::vector<std::string> lines;
    char buf[2048];
    while (connected()) {
        auto n = recv(static_cast<SOCKET>(m_sock), buf, sizeof(buf), 0);
        if (n > 0) m_in.append(buf, n);
        else {
            if (n == 0 || !wouldBlock()) close();
            break;
        }
    }
    size_t end;
    while ((end = m_in.find('\n')) != std::string::npos) {
        lines.push_back(m_in.substr(0, end));
        m_in.erase(0, end + 1);
    }
    return lines;
}

void Net::close() {
    if (connected()) closeSock(static_cast<SOCKET>(m_sock));
    m_sock = -1;
    m_out.clear();
}
