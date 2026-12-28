#include "net/p2p_discovery.h"
#include "core/logger.h"

#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <random>
#include <sstream>

namespace mbcoop::net {

namespace {

// Unambiguous 32-char alphabet (omits 0, 1, I, O to prevent typos)
constexpr char kAlphabet[33] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

int AlphabetIndex(char c) {
    char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (int i = 0; i < 32; ++i) {
        if (kAlphabet[i] == u) return i;
    }
    return -1;
}

uint8_t ComputeCrc8(const uint8_t* data, size_t len) {
    uint8_t crc = 0x5A;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x80) crc = static_cast<uint8_t>((crc << 1) ^ 0x07);
            else crc <<= 1;
        }
    }
    return crc;
}

bool ParseHttpUrl(const std::string& url, std::string& host, uint16_t& port, std::string& path) {
    const std::string prefix = "http://";
    if (url.size() <= prefix.size() || url.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    std::string rest = url.substr(prefix.size());
    size_t slash = rest.find('/');
    std::string hostPort = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    path = (slash == std::string::npos) ? "/" : rest.substr(slash);

    size_t colon = hostPort.find(':');
    if (colon == std::string::npos) {
        host = hostPort;
        port = 80;
    } else {
        host = hostPort.substr(0, colon);
        try {
            port = static_cast<uint16_t>(std::stoi(hostPort.substr(colon + 1)));
        } catch (...) {
            port = 80;
        }
    }
    return !host.empty();
}

std::string HttpExchange(const std::string& host, uint16_t port, const std::string& request, int timeoutMs = 1500) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return {};

    DWORD tv = static_cast<DWORD>(timeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        closesocket(s);
        return {};
    }

    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        return {};
    }

    int sent = 0;
    while (sent < static_cast<int>(request.size())) {
        int n = send(s, request.data() + sent, static_cast<int>(request.size()) - sent, 0);
        if (n <= 0) break;
        sent += n;
    }

    std::string response;
    char buf[2048];
    while (response.size() < 65536) {
        int n = recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        response.append(buf, n);
    }

    closesocket(s);
    return response;
}

std::string ExtractXmlTag(const std::string& xml, const std::string& tag, size_t startPos = 0) {
    std::string openTag = "<" + tag + ">";
    std::string closeTag = "</" + tag + ">";
    size_t a = xml.find(openTag, startPos);
    if (a == std::string::npos) return {};
    a += openTag.size();
    size_t b = xml.find(closeTag, a);
    if (b == std::string::npos) return {};
    return xml.substr(a, b - a);
}

} // namespace

std::string EncodeP2PCode(const P2PEndpointInfo& info) {
    // 9-byte binary payload: IPv4 (4B net) | Port (2B BE) | Pin (2B BE) | CRC8 (1B)
    uint8_t raw[9]{};
    std::memcpy(raw, &info.ipv4NetworkOrder, 4);
    raw[4] = static_cast<uint8_t>((info.port >> 8) & 0xFF);
    raw[5] = static_cast<uint8_t>(info.port & 0xFF);
    raw[6] = static_cast<uint8_t>((info.lobbyPin >> 8) & 0xFF);
    raw[7] = static_cast<uint8_t>(info.lobbyPin & 0xFF);
    raw[8] = ComputeCrc8(raw, 8);

    // Encode 72 bits into 15 Base32 symbols (15 * 5 = 75 bits, 3 trailing zero bits)
    std::string chars;
    chars.reserve(15);
    uint32_t bitBuf = 0;
    int bitCount = 0;
    for (int i = 0; i < 9; ++i) {
        bitBuf = (bitBuf << 8) | raw[i];
        bitCount += 8;
        while (bitCount >= 5) {
            bitCount -= 5;
            chars.push_back(kAlphabet[(bitBuf >> bitCount) & 0x1F]);
        }
    }
    if (bitCount > 0) {
        chars.push_back(kAlphabet[(bitBuf << (5 - bitCount)) & 0x1F]);
    }

    return "MB-" + chars.substr(0, 5) + "-" + chars.substr(5, 5) + "-" + chars.substr(10, 5);
}

bool DecodeP2PCode(const std::string& code, P2PEndpointInfo& outInfo, std::string& outError) {
    std::string clean;
    clean.reserve(code.size());
    for (char c : code) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            clean.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (clean.size() >= 2 && clean[0] == 'M' && clean[1] == 'B') {
        clean.erase(0, 2);
    }
    if (clean.size() != 15) {
        outError = "Invalid P2P code length (expected MB-XXXXX-XXXXX-XXXXX)";
        return false;
    }

    uint8_t raw[9]{};
    uint32_t bitBuf = 0;
    int bitCount = 0;
    int byteIdx = 0;
    for (char c : clean) {
        int val = AlphabetIndex(c);
        if (val < 0) {
            outError = "Invalid character in P2P code";
            return false;
        }
        bitBuf = (bitBuf << 5) | static_cast<uint32_t>(val);
        bitCount += 5;
        if (bitCount >= 8 && byteIdx < 9) {
            bitCount -= 8;
            raw[byteIdx++] = static_cast<uint8_t>((bitBuf >> bitCount) & 0xFF);
        }
    }

    uint8_t expectedCrc = ComputeCrc8(raw, 8);
    if (raw[8] != expectedCrc) {
        outError = "Invalid P2P code (checksum mismatch - check for typos)";
        return false;
    }

    std::memcpy(&outInfo.ipv4NetworkOrder, raw, 4);
    outInfo.port = static_cast<uint16_t>((static_cast<uint16_t>(raw[4]) << 8) | raw[5]);
    outInfo.lobbyPin = static_cast<uint16_t>((static_cast<uint16_t>(raw[6]) << 8) | raw[7]);
    if (outInfo.ipv4NetworkOrder == 0 || outInfo.port == 0) {
        outError = "Decoded P2P code contains empty endpoint";
        return false;
    }
    outError.clear();
    return true;
}

std::string Ipv4ToString(uint32_t ipv4Net) {
    char buf[INET_ADDRSTRLEN]{};
    in_addr addr{};
    addr.s_addr = ipv4Net;
    if (inet_ntop(AF_INET, &addr, buf, sizeof(buf))) {
        return std::string(buf);
    }
    return "127.0.0.1";
}

uint32_t DiscoverLocalIpv4() {
    // UDP connect trick: asks OS routing table which local interface reaches the Internet
    // without actually transmitting any packets.
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return htonl(INADDR_LOOPBACK);

    sockaddr_in remote{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);

    uint32_t result = htonl(INADDR_LOOPBACK);
    if (connect(s, reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == 0) {
        sockaddr_in local{};
        int len = sizeof(local);
        if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0 && local.sin_addr.s_addr != 0) {
            result = local.sin_addr.s_addr;
        }
    }
    closesocket(s);
    return result;
}

bool DiscoverPublicEndpointViaStun(SOCKET boundUdpSock, uint32_t& outIpv4Net, uint16_t& outPort) {
    if (boundUdpSock == INVALID_SOCKET) return false;

    static constexpr const char* kStunServers[] = {
        "stun.cloudflare.com",
        "stun.l.google.com"
    };
    static constexpr uint16_t kStunPorts[] = {3478, 19302};

    // Build 20-byte RFC 5389 STUN Binding Request
    uint8_t req[20]{};
    req[0] = 0x00; req[1] = 0x01; // Binding Request
    req[2] = 0x00; req[3] = 0x00; // Message Length = 0
    req[4] = 0x21; req[5] = 0x12; req[6] = 0xA4; req[7] = 0x42; // Magic Cookie

    std::random_device rd;
    for (int i = 8; i < 20; ++i) {
        req[i] = static_cast<uint8_t>(rd() & 0xFF);
    }

    for (int sIdx = 0; sIdx < 2; ++sIdx) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        std::string portStr = std::to_string(kStunPorts[sIdx]);
        if (getaddrinfo(kStunServers[sIdx], portStr.c_str(), &hints, &res) != 0 || !res) {
            continue;
        }
        sockaddr_in stunAddr = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
        freeaddrinfo(res);

        sendto(boundUdpSock, reinterpret_cast<const char*>(req), sizeof(req), 0,
               reinterpret_cast<sockaddr*>(&stunAddr), sizeof(stunAddr));

        // Wait up to 700 ms for matching STUN Binding Response
        for (int waitIter = 0; waitIter < 35; ++waitIter) {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(boundUdpSock, &readSet);
            timeval tv{};
            tv.tv_usec = 20000; // 20 ms

            int ready = select(0, &readSet, nullptr, nullptr, &tv);
            if (ready <= 0) continue;

            uint8_t resp[512]{};
            sockaddr_in from{};
            int fromLen = sizeof(from);
            int n = recvfrom(boundUdpSock, reinterpret_cast<char*>(resp), sizeof(resp), 0,
                             reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n < 20) continue;
            if (resp[0] != 0x01 || resp[1] != 0x01) continue; // Binding Success Response
            if (std::memcmp(resp + 8, req + 8, 12) != 0) continue;

            uint16_t msgLen = static_cast<uint16_t>((resp[2] << 8) | resp[3]);
            int endPos = (std::min)(n, 20 + static_cast<int>(msgLen));
            int pos = 20;
            while (pos + 4 <= endPos) {
                uint16_t attrType = static_cast<uint16_t>((resp[pos] << 8) | resp[pos + 1]);
                uint16_t attrLen  = static_cast<uint16_t>((resp[pos + 2] << 8) | resp[pos + 3]);
                pos += 4;
                if (pos + attrLen > endPos) break;

                // 0x0020 = XOR-MAPPED-ADDRESS, 0x0001 = MAPPED-ADDRESS
                if ((attrType == 0x0020 || attrType == 0x0001) && attrLen >= 8 && resp[pos + 1] == 0x01) {
                    uint16_t rawPort = static_cast<uint16_t>((resp[pos + 2] << 8) | resp[pos + 3]);
                    uint8_t ipBytes[4]{resp[pos + 4], resp[pos + 5], resp[pos + 6], resp[pos + 7]};
                    if (attrType == 0x0020) {
                        rawPort ^= 0x2112;
                        ipBytes[0] ^= 0x21;
                        ipBytes[1] ^= 0x12;
                        ipBytes[2] ^= 0xA4;
                        ipBytes[3] ^= 0x42;
                    }
                    std::memcpy(&outIpv4Net, ipBytes, 4);
                    outPort = rawPort;
                    return true;
                }
                // Attributes are padded to 4-byte boundaries
                pos += (attrLen + 3) & ~3;
            }
        }
    }
    return false;
}

bool TryUpnpMapUdpPort(uint16_t udpPort, const std::string& localIp, P2PNatResult& outResult) {
    outResult.upnpMapped = false;
    outResult.upnpStatus = "UPnP router not found (LAN / manual forward / VPN still work)";

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;

    DWORD tv = 1200;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));

    sockaddr_in ssdpAddr{};
    ssdpAddr.sin_family = AF_INET;
    ssdpAddr.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &ssdpAddr.sin_addr);

    const char* msearch =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 1\r\n"
        "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";

    sendto(s, msearch, static_cast<int>(std::strlen(msearch)), 0,
           reinterpret_cast<sockaddr*>(&ssdpAddr), sizeof(ssdpAddr));

    char buf[2048]{};
    sockaddr_in from{};
    int fromLen = sizeof(from);
    int n = recvfrom(s, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
    closesocket(s);

    if (n <= 0) {
        return false;
    }

    std::string ssdpResp(buf, n);
    std::string lower = ssdpResp;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    size_t locPos = lower.find("location:");
    if (locPos == std::string::npos) return false;
    locPos += 9;
    while (locPos < ssdpResp.size() && (ssdpResp[locPos] == ' ' || ssdpResp[locPos] == '\t')) ++locPos;
    size_t lineEnd = ssdpResp.find_first_of("\r\n", locPos);
    std::string locationUrl = ssdpResp.substr(locPos, lineEnd - locPos);

    std::string descHost, descPath;
    uint16_t descPort = 80;
    if (!ParseHttpUrl(locationUrl, descHost, descPort, descPath)) {
        return false;
    }

    std::ostringstream getReq;
    getReq << "GET " << descPath << " HTTP/1.1\r\n"
           << "Host: " << descHost << ":" << descPort << "\r\n"
           << "Connection: close\r\n\r\n";
    std::string descXml = HttpExchange(descHost, descPort, getReq.str());
    if (descXml.empty()) return false;

    static constexpr const char* kServices[] = {
        "urn:schemas-upnp-org:service:WANIPConnection:1",
        "urn:schemas-upnp-org:service:WANIPConnection:2",
        "urn:schemas-upnp-org:service:WANPPPConnection:1"
    };

    std::string chosenService;
    std::string controlUrl;
    for (const char* svc : kServices) {
        size_t p = descXml.find(svc);
        if (p != std::string::npos) {
            std::string ctrl = ExtractXmlTag(descXml, "controlURL", p);
            if (!ctrl.empty()) {
                chosenService = svc;
                controlUrl = ctrl;
                break;
            }
        }
    }
    if (chosenService.empty() || controlUrl.empty()) {
        outResult.upnpStatus = "Router found but UPnP WANIPConnection disabled";
        return false;
    }

    std::string ctrlHost = descHost;
    uint16_t ctrlPort = descPort;
    std::string ctrlPath = controlUrl;
    if (controlUrl.rfind("http://", 0) == 0) {
        ParseHttpUrl(controlUrl, ctrlHost, ctrlPort, ctrlPath);
    } else if (controlUrl[0] != '/') {
        ctrlPath = "/" + controlUrl;
    }

    std::ostringstream soapBody;
    soapBody << "<?xml version=\"1.0\"?>"
             << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
             << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
             << "<s:Body>"
             << "<u:AddPortMapping xmlns:u=\"" << chosenService << "\">"
             << "<NewRemoteHost></NewRemoteHost>"
             << "<NewExternalPort>" << udpPort << "</NewExternalPort>"
             << "<NewProtocol>UDP</NewProtocol>"
             << "<NewInternalPort>" << udpPort << "</NewInternalPort>"
             << "<NewInternalClient>" << localIp << "</NewInternalClient>"
             << "<NewEnabled>1</NewEnabled>"
             << "<NewPortMappingDescription>MegabonkCoopP2P</NewPortMappingDescription>"
             << "<NewLeaseDuration>3600</NewLeaseDuration>"
             << "</u:AddPortMapping>"
             << "</s:Body></s:Envelope>";

    std::string bodyStr = soapBody.str();
    std::ostringstream postReq;
    postReq << "POST " << ctrlPath << " HTTP/1.1\r\n"
            << "Host: " << ctrlHost << ":" << ctrlPort << "\r\n"
            << "Content-Type: text/xml; charset=\"utf-8\"\r\n"
            << "SOAPACTION: \"" << chosenService << "#AddPortMapping\"\r\n"
            << "Content-Length: " << bodyStr.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << bodyStr;

    std::string postResp = HttpExchange(ctrlHost, ctrlPort, postReq.str());
    if (postResp.find("200 OK") != std::string::npos) {
        outResult.upnpMapped = true;
        outResult.upnpStatus = "UPnP Auto-Forwarded UDP :" + std::to_string(udpPort);
        outResult.upnpControlHost = ctrlHost;
        outResult.upnpControlPort = ctrlPort;
        outResult.upnpControlPath = ctrlPath;
        outResult.upnpServiceType = chosenService;
        log::Info("UPnP successfully forwarded UDP port %u -> %s:%u", udpPort, localIp.c_str(), udpPort);
        return true;
    }

    outResult.upnpStatus = "UPnP rejected by router (manual port forward or LAN/VPN available)";
    return false;
}

void TryUpnpUnmapUdpPort(uint16_t udpPort, const P2PNatResult& natInfo) {
    if (!natInfo.upnpMapped || natInfo.upnpControlHost.empty() || natInfo.upnpServiceType.empty()) {
        return;
    }

    std::ostringstream soapBody;
    soapBody << "<?xml version=\"1.0\"?>"
             << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
             << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
             << "<s:Body>"
             << "<u:DeletePortMapping xmlns:u=\"" << natInfo.upnpServiceType << "\">"
             << "<NewRemoteHost></NewRemoteHost>"
             << "<NewExternalPort>" << udpPort << "</NewExternalPort>"
             << "<NewProtocol>UDP</NewProtocol>"
             << "</u:DeletePortMapping>"
             << "</s:Body></s:Envelope>";

    std::string bodyStr = soapBody.str();
    std::ostringstream postReq;
    postReq << "POST " << natInfo.upnpControlPath << " HTTP/1.1\r\n"
            << "Host: " << natInfo.upnpControlHost << ":" << natInfo.upnpControlPort << "\r\n"
            << "Content-Type: text/xml; charset=\"utf-8\"\r\n"
            << "SOAPACTION: \"" << natInfo.upnpServiceType << "#DeletePortMapping\"\r\n"
            << "Content-Length: " << bodyStr.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << bodyStr;

    HttpExchange(natInfo.upnpControlHost, natInfo.upnpControlPort, postReq.str(), 600);
}

} // namespace mbcoop::net
