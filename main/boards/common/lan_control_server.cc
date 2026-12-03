#include "lan_control_server.h"

#include "mcp_server.h"
#include "settings.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <cJSON.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

static const char* TAG = "LanControl";

namespace {
constexpr size_t kMaxFrameBytes = 4096;
constexpr int kMaxRpcPerSecond = 10;
constexpr const char* kCapsToolName = "self.oa.caps";
constexpr const char* kBearerPrefix = "Bearer ";
}  // namespace

LanControlServer* LanControlServer::instance_ = nullptr;

LanControlServer::LanControlServer() : server_handle_(nullptr) { instance_ = this; }

LanControlServer::~LanControlServer() {
    Stop();
    instance_ = nullptr;
}

bool LanControlServer::TokenEquals(const std::string& a, const std::string& b) {
    // Constant-time over the longer input so length mismatch does not leak
    // through early exit. Tokens are provisioning secrets, not passwords.
    size_t max_len = std::max(a.size(), b.size());
    uint8_t diff = a.size() == b.size() ? 0 : 1;
    for (size_t i = 0; i < max_len; ++i) {
        char ca = i < a.size() ? a[i] : 0;
        char cb = i < b.size() ? b[i] : 0;
        diff |= static_cast<uint8_t>(ca ^ cb);
    }
    return diff == 0;
}

bool LanControlServer::AllowsUnpaired() const {
#if CONFIG_LAN_CONTROL_ALLOW_UNPAIRED
    Settings settings("lan");
    if (settings.GetString("token").empty()) {
        return true;
    }
#endif
    return false;
}

bool LanControlServer::HandshakeAuthed(httpd_req_t* req) const {
    Settings settings("lan");
    const std::string expected = settings.GetString("token");
    if (expected.empty()) {
        // Unpaired device: dev-mode behavior is governed by Kconfig.
        return AllowsUnpaired();
    }

    size_t len = httpd_req_get_hdr_value_len(req, "Authorization");
    if (len == 0 || len > 256) {
        return false;
    }
    std::string header(len + 1, '\0');
    if (httpd_req_get_hdr_value_str(req, "Authorization", header.data(), header.size()) != ESP_OK) {
        return false;
    }
    header.resize(len);
    if (header.compare(0, strlen(kBearerPrefix), kBearerPrefix) != 0) {
        return false;
    }
    return TokenEquals(header.substr(strlen(kBearerPrefix)), expected);
}

esp_err_t LanControlServer::WsHandler(httpd_req_t* req) {
    if (instance_ == nullptr) {
        return ESP_FAIL;
    }

    if (req->method == HTTP_GET) {
        instance_->AddClient(req);
        return ESP_OK;
    }

    httpd_ws_frame_t ws_pkt = {};
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read WebSocket frame length: %d", ret);
        return ret;
    }

    uint8_t* buf = nullptr;
    if (ws_pkt.len > 0) {
        buf = static_cast<uint8_t*>(calloc(1, ws_pkt.len + 1));
        if (buf == nullptr) {
            ESP_LOGE(TAG, "Failed to allocate WebSocket frame buffer");
            return ESP_ERR_NO_MEM;
        }

        ws_pkt.payload = buf;
        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read WebSocket frame payload: %d", ret);
            free(buf);
            return ret;
        }
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        instance_->RemoveClient(req);
        free(buf);
        return ESP_OK;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_TEXT) {
        if (ws_pkt.len > 0 && buf != nullptr) {
            buf[ws_pkt.len] = '\0';
            instance_->HandleMessage(req, reinterpret_cast<const char*>(buf), ws_pkt.len);
        }
    } else {
        ESP_LOGW(TAG, "Unsupported WebSocket frame type: %d", ws_pkt.type);
    }

    free(buf);
    return ESP_OK;
}

bool LanControlServer::Start(int port) {
    if (server_handle_ != nullptr) {
        return true;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.max_open_sockets = 7;
    config.ctrl_port = 32769;

    httpd_uri_t ws_uri = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = WsHandler,
        .user_ctx = nullptr,
        .is_websocket = true,
    };

    if (httpd_start(&server_handle_, &config) == ESP_OK) {
        httpd_register_uri_handler(server_handle_, &ws_uri);
        ESP_LOGI(TAG, "LAN control server started on port %d", port);
        if (AllowsUnpaired()) {
            ESP_LOGW(TAG,
                     "No pairing token in NVS — LAN control is UNAUTHENTICATED "
                     "(dev mode, CONFIG_LAN_CONTROL_ALLOW_UNPAIRED)");
        }
        return true;
    }

    ESP_LOGE(TAG, "Failed to start LAN control server");
    return false;
}

void LanControlServer::Stop() {
    if (server_handle_ != nullptr) {
        httpd_stop(server_handle_);
        server_handle_ = nullptr;
        clients_.clear();
        ESP_LOGI(TAG, "LAN control server stopped");
    }
}

bool LanControlServer::RateLimited(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) {
        return true;
    }
    const uint32_t now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    ClientState& state = it->second;
    if (now_ms - state.window_start_ms >= 1000) {
        state.window_start_ms = now_ms;
        state.window_count = 0;
    }
    ++state.window_count;
    return state.window_count > kMaxRpcPerSecond;
}

namespace {
struct WsSendJob {
    httpd_handle_t server;
    int fd;
    char* payload;
    size_t len;
};

// esp_http_server documents httpd_ws_send_frame_async for use *inside* an
// httpd_queue_work job — it does not copy the payload, so the buffer must
// stay alive until the send actually executes on the httpd task. The job
// owns the copy and releases it after the send attempt.
void WsSendJobRun(void* arg) {
    WsSendJob* job = static_cast<WsSendJob*>(arg);
    httpd_ws_frame_t ws_pkt = {};
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;
    ws_pkt.payload = reinterpret_cast<uint8_t*>(job->payload);
    ws_pkt.len = job->len;
    ws_pkt.final = true;
    esp_err_t ret = httpd_ws_send_frame_async(job->server, job->fd, &ws_pkt);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Reply send failed fd=%d err=%d", job->fd, ret);
    }
    free(job->payload);
    free(job);
}
}  // namespace

void LanControlServer::SendToSocket(int fd, const std::string& message) {
    if (server_handle_ == nullptr) {
        return;
    }
    auto* job = static_cast<WsSendJob*>(malloc(sizeof(WsSendJob)));
    if (job == nullptr) {
        return;
    }
    job->payload = static_cast<char*>(malloc(message.size() + 1));
    if (job->payload == nullptr) {
        free(job);
        return;
    }
    memcpy(job->payload, message.c_str(), message.size() + 1);
    job->server = server_handle_;
    job->fd = fd;
    job->len = message.size();
    if (httpd_queue_work(server_handle_, WsSendJobRun, job) != ESP_OK) {
        free(job->payload);
        free(job);
    }
}

void LanControlServer::HandleMessage(httpd_req_t* req, const char* data, size_t len) {
    if (data == nullptr || len == 0) {
        return;
    }
    if (len > kMaxFrameBytes) {
        ESP_LOGE(TAG, "LAN control frame too long: %zu bytes", len);
        return;
    }

    const int fd = httpd_req_to_sockfd(req);
    if (RateLimited(fd)) {
        ESP_LOGW(TAG, "LAN control rate limit exceeded fd=%d — frame dropped", fd);
        return;
    }

    char* temp_buf = static_cast<char*>(malloc(len + 1));
    if (temp_buf == nullptr) {
        return;
    }
    memcpy(temp_buf, data, len);
    temp_buf[len] = '\0';

    cJSON* root = cJSON_Parse(temp_buf);
    free(temp_buf);
    if (root == nullptr) {
        ESP_LOGW(TAG, "Unparseable LAN control frame");
        return;
    }

    // Shape detection: upstream wrapper {"type":"mcp","payload":{...}} or the
    // app's bare JSON-RPC envelope. Replies mirror the inbound shape.
    bool wrapped = false;
    cJSON* payload = nullptr;
    cJSON* type = cJSON_GetObjectItem(root, "type");
    if (type != nullptr && cJSON_IsString(type) && strcmp(type->valuestring, "mcp") == 0) {
        payload = cJSON_GetObjectItem(root, "payload");
        wrapped = payload != nullptr;
    } else {
        payload = root;
    }

    if (payload == nullptr) {
        ESP_LOGW(TAG, "LAN control frame carries no usable payload");
        cJSON_Delete(root);
        return;
    }

    // Auth gate (LAN_PROTOCOL.md D4): unauthenticated sockets reach exactly
    // one method — the capability probe. Everything else is rejected before
    // it can touch the shared tool dispatch.
    auto client_it = clients_.find(fd);
    const bool authed = client_it != clients_.end() && client_it->second.authed;
    if (!authed) {
        bool is_caps_probe = false;
        cJSON* method = cJSON_GetObjectItemCaseSensitive(payload, "method");
        if (method != nullptr && cJSON_IsString(method) &&
            strcmp(method->valuestring, "tools/call") == 0) {
            cJSON* params = cJSON_GetObjectItemCaseSensitive(payload, "params");
            cJSON* name =
                params == nullptr ? nullptr : cJSON_GetObjectItemCaseSensitive(params, "name");
            is_caps_probe = name != nullptr && cJSON_IsString(name) &&
                            strcmp(name->valuestring, kCapsToolName) == 0;
        }
        if (!is_caps_probe) {
            cJSON* id = cJSON_GetObjectItemCaseSensitive(payload, "id");
            std::string reply = "{\"jsonrpc\":\"2.0\",\"id\":";
            reply += cJSON_IsNumber(id)   ? std::to_string(static_cast<int64_t>(id->valuedouble))
                     : cJSON_IsString(id) ? std::string("\"") + id->valuestring + "\""
                                          : "null";
            reply += ",\"error\":{\"code\":-32001,\"message\":\"lan auth required\"}}";
            if (wrapped) {
                reply = std::string("{\"type\":\"mcp\",\"payload\":") + reply + "}";
            }
            SendToSocket(fd, reply);
            cJSON_Delete(root);
            return;
        }
    }

    // Reply routing (LAN_PROTOCOL.md D2): the ResponseSender writes back to
    // the originating socket — never to the cloud channel. Tool execution may
    // complete on another task, hence the async send API.
    const bool reply_wrapped = wrapped;
    auto sender = [this, fd, reply_wrapped](const std::string& message) {
        if (reply_wrapped) {
            SendToSocket(fd, std::string("{\"type\":\"mcp\",\"payload\":") + message + "}");
        } else {
            SendToSocket(fd, message);
        }
    };

    // Ownership note: in the bare case payload IS root; in the wrapped case
    // it is a child of root. Either way a single cJSON_Delete(root) releases
    // the whole tree — ParseMessage is synchronous and never retains the
    // tree, matching upstream electron-bot semantics.
    McpServer::GetInstance().ParseMessage(payload, std::move(sender));
    cJSON_Delete(root);
}

void LanControlServer::AddClient(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    ClientState state;
    state.authed = HandshakeAuthed(req);
    clients_[fd] = state;
    ESP_LOGI(TAG, "LAN control client connected fd=%d authed=%d (total: %zu)", fd,
             state.authed ? 1 : 0, clients_.size());
}

void LanControlServer::RemoveClient(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    clients_.erase(fd);
    ESP_LOGI(TAG, "LAN control client disconnected fd=%d (total: %zu)", fd, clients_.size());
}

size_t LanControlServer::GetClientCount() const { return clients_.size(); }

void LanControlServer::BroadcastMessage(const std::string& message) {
    if (server_handle_ == nullptr || clients_.empty()) {
        return;
    }
    for (auto& [fd, state] : clients_) {
        (void)state;
        SendToSocket(fd, message);
    }
}
