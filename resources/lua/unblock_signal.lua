-- Send a UDP signal packet to 127.0.0.1.
-- signal_type: signal type (e.g. LOG, CHECK, ERR, VALID, EXHAUSTED, READY, LATEST)
-- key: signal name (optional)
-- val: value (optional)
-- port: destination port (default 9999 for IPC/unblock)
function send_signal(signal_type, key, val, port)
    local payload = signal_type
    if key then
        payload = payload .. ":" .. key
    end
    if val then
        payload = payload .. ":" .. tostring(val)
    end

    local dis = {
        ip = {
            ip_src = pton("127.0.0.1"),
            ip_dst = pton("127.0.0.1"),
            ip_p = IPPROTO_UDP,
            ip_id = 0,
            ip_off = 0,
            ip_ttl = 64,
            ip_tos = 0
        },
        udp = {
            uh_sport = 0,
            uh_dport = port or 9999
        },
        payload = payload
    }
    rawsend_dissect(dis, {
        repeats = 1
    })
end

-- ULOG - sends a log line to unblock (over IPC) and to DLOG (winws2.exe.log).
-- key: message level - "OK", "WARNING", "INFO"
-- val: message text (prefer the "zapret:" prefix)
-- Examples:
--   ULOG("OK", "zapret:auto_strategy: CONFIRMED strategy_1->discord.com")
--   ULOG("WARNING", "zapret:auto_strategy: FAIL strategy_1 RST->discord.com")
--   ULOG("INFO", "zapret:check youtube.com")
function ULOG(key, val)
    send_signal("LOG", key, val)
    DLOG(val)
end
