#pragma once

#include <cstdint>
#include <string>
#include <winsock2.h>

namespace mbcoop::net {

struct P2PEndpointInfo {
    uint32_t ipv4NetworkOrder = 0; // Big-endian IPv4 (sin_addr.s_addr)
    uint16_t port = 0;             // Host byte order
    uint16_t lobbyPin = 0;         // 0 = public/open, non-zero = private lobby PIN
};

struct P2PNatResult {
    bool upnpMapped = false;
    std::string upnpStatus = "Not attempted";
    std::string upnpControlHost;
    uint16_t upnpControlPort = 0;
    std::string upnpControlPath;
    std::string upnpServiceType;

    bool hasPublicIp = false;
    uint32_t publicIpv4Net = 0;
    uint16_t publicPort = 0;
    std::string publicIpStr;

    uint32_t localIpv4Net = 0;
    std::string localIpStr;
};

// Self-contained Base32 P2P Invite Code encoder/decoder (zero external server).
// Format: "MB-XXXXX-XXXXX-XXXXX" (9 bytes: IPv4 + Port + LobbyPIN + CRC8).
std::string EncodeP2PCode(const P2PEndpointInfo& info);
bool DecodeP2PCode(const std::string& code, P2PEndpointInfo& outInfo, std::string& outError);

// Converts network-order IPv4 to dotted string (e.g. "192.168.1.42").
std::string Ipv4ToString(uint32_t ipv4Net);

// Discovers the local LAN IPv4 address used for outbound traffic.
uint32_t DiscoverLocalIpv4();

// Queries public STUN servers on the given already-bound UDP socket to discover
// the NAT-mapped public IPv4 & port (RFC 5389 Binding Request).
bool DiscoverPublicEndpointViaStun(SOCKET boundUdpSock, uint32_t& outIpv4Net, uint16_t& outPort);

// Attempts automatic UPnP IGD UDP port forwarding on the local router.
bool TryUpnpMapUdpPort(uint16_t udpPort, const std::string& localIp, P2PNatResult& outResult);

// Removes a previously created UPnP port mapping cleanly.
void TryUpnpUnmapUdpPort(uint16_t udpPort, const P2PNatResult& natInfo);

} // namespace mbcoop::net
