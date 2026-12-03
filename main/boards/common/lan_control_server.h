#ifndef LAN_CONTROL_SERVER_H
#define LAN_CONTROL_SERVER_H

#include <esp_http_server.h>

#include <map>
#include <string>

// LAN control server — board-agnostic websocket endpoint for direct app
// control, promoted from electron-bot's websocket_control_server and extended
// per docs/robot/LAN_PROTOCOL.md (OpenAgent FW4):
//
//  - Replies are routed back to the originating LAN socket through the
//    McpServer ResponseSender hook instead of falling through to the cloud
//    protocol (upstream electron-bot behavior, which makes LAN control
//    one-way whenever the cloud path is absent or slow).
//  - Bearer-token auth at the handshake, validated against the NVS pairing
//    token written at claim time. Unauthenticated sockets may only probe
//    `self.oa.caps` — every other tools/call is rejected before dispatch.
//  - Accepts both bare JSON-RPC frames (the app's envelope) and the upstream
//    {"type":"mcp","payload":{...}} wrapper; replies match the inbound shape.
//  - Per-socket rate limiting: 10 RPC/s, excess frames dropped.
class LanControlServer {
public:
    LanControlServer();
    ~LanControlServer();

    bool Start(int port = 8080);
    void Stop();

    size_t GetClientCount() const;
    void BroadcastMessage(const std::string& message);

    // Constant-time comparison — exposed for testing.
    static bool TokenEquals(const std::string& a, const std::string& b);

private:
    httpd_handle_t server_handle_;

    struct ClientState {
        bool authed = false;
        uint32_t window_start_ms = 0;
        int window_count = 0;
    };
    std::map<int, ClientState> clients_;

    static esp_err_t WsHandler(httpd_req_t* req);

    void HandleMessage(httpd_req_t* req, const char* data, size_t len);
    void AddClient(httpd_req_t* req);
    void RemoveClient(httpd_req_t* req);
    bool HandshakeAuthed(httpd_req_t* req) const;
    bool AllowsUnpaired() const;
    bool RateLimited(int fd);
    void SendToSocket(int fd, const std::string& message);

    static LanControlServer* instance_;
};

#endif  // LAN_CONTROL_SERVER_H
