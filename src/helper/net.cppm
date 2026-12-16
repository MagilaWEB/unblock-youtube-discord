export module helper.net;

import ext.windows;
import helper.types;

/** Winsock init/cleanup RAII. */
export class Winsock
{
	WSADATA _data{};

public:
	Winsock();
	~Winsock();
	Winsock(const Winsock&)			   = delete;
	Winsock& operator=(const Winsock&) = delete;
};

/** UDP socket with RAII lifecycle management. */
export class UdpSocket
{
	SOCKET _fd{ INVALID_SOCKET };

public:
	UdpSocket() = default;
	~UdpSocket();
	UdpSocket(const UdpSocket&)			   = delete;
	UdpSocket& operator=(const UdpSocket&) = delete;

	bool create();
	/** Bind the socket to a port on INADDR_ANY. */
	bool bind(u32 port) const;
	bool nonBlocking() const;
	/** Grow kernel send/receive buffers: loopback storms of tiny helper
	 *  datagrams overflow the defaults and the UI undercounts. */
	bool setBufferSize(int bytes) const;
	/** Bound local port in host byte order, 0 if not bound. */
	u32	 localPort() const;
	void sendTo(std::string_view message, u32 ip, u32 port) const;
	/** Receive a datagram, returns its length (<=0 - no data). */
	int	 recvFrom(char* buffer, int buffer_size, sockaddr_in& from) const;
};
