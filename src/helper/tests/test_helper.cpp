#include "test_forwards.h"

#include <catch2/catch_test_macros.hpp>

import std;
import ext.curl;
import helper.curl_client;
import helper.config;
import helper.types;
import helper.zapret_helper;

/** Test harness with friend access to ZapretHelper internals. */
class ZapretHelperTest
{
public:
	ZapretHelper helper;

	bool isValidHost(std::string_view host) const { return ZapretHelper::_isValidHost(host); }

	void addHost(std::string_view host) { helper._addHost(host); }

	void handleMessage(std::string_view message) { helper._handleMessage(message); }

	const std::unordered_set<std::string>&									knownHosts() const { return helper._known_hosts; }
	const std::unordered_set<std::string>&									queue() const { return helper._queue; }
	const std::unordered_set<std::string>&									inCheck() const { return helper._in_check; }
	const std::unordered_map<std::string, ZapretHelper::ErrorInfo>&			errorHosts() const { return helper._error_hosts; }
	const std::unordered_map<std::string, std::string>&						valid() const { return helper._valid_hosts; }
	const std::unordered_map<std::string, ZapretHelper::ErrorInfo>&			exhaustedHosts() const { return helper._exhausted_hosts; }
	const std::unordered_map<std::string, ZapretHelper::ErrorInfo>&			unjudgedHosts() const { return helper._unjudged_hosts; }
	std::unordered_map<std::string, std::chrono::steady_clock::time_point>& probedAt() { return helper._probed_at; }
	void																	refreshUnjudged() { helper._refreshUnjudged(); }
	std::string																exhaustedStrategy(const std::string& host) const
	{
		auto it = helper._exhausted_hosts.find(host);
		return it == helper._exhausted_hosts.end() ? std::string{} : it->second.strategy;
	}

	// helpers for ErrorInfo
	std::string errorStrategy(const std::string& host) const
	{
		auto it = helper._error_hosts.find(host);
		return it == helper._error_hosts.end() ? std::string{} : it->second.strategy;
	}
	void setErrorTimes(const std::string& host, std::chrono::steady_clock::time_point firstSeen, std::chrono::steady_clock::time_point lastQueued)
	{
		if (const auto it = helper._error_hosts.find(host); it != helper._error_hosts.end())
		{
			it->second.first = firstSeen;
			it->second.last	 = lastQueued;
		}
	}
	void setExhaustedTimes(const std::string& host, std::chrono::steady_clock::time_point firstSeen, std::chrono::steady_clock::time_point lastQueued)
	{
		if (const auto it = helper._exhausted_hosts.find(host); it != helper._exhausted_hosts.end())
		{
			it->second.first = firstSeen;
			it->second.last	 = lastQueued;
		}
	}
	void setInCheck(const std::string& host, bool value)
	{
		if (value)
			helper._in_check.insert(host);
		else
			helper._in_check.erase(host);
	}

	void clearQueue() { helper._queue.clear(); }

	// Simulate the worker's probe lifecycle without running curl.
	void beginCheck(const std::string& host)
	{
		helper._in_check.insert(host);
		helper._cancel[host] = std::make_shared<std::atomic<bool>>(false);
	}
	void endCheck(const std::string& host)
	{
		std::lock_guard lock(helper._mutex);
		helper._endCheck(host);
	}
	bool cancelArmed(const std::string& host) const
	{
		const auto it = helper._cancel.find(host);
		return it != helper._cancel.end() && it->second->load();
	}
	const std::unordered_set<std::string>& pending() const { return helper._pending; }

	void idleStep() { helper._idleStep(); }
	void setLastRecheckNow() { helper._last_recheck = std::chrono::steady_clock::now(); }
	void setLastRecheckInPast() { helper._last_recheck -= helper._recheck_interval + std::chrono::seconds(1); }

	void   applyConfig(const HelperConfig& cfg) { helper.applyConfig(cfg); }
	u32	   poolSize() const { return helper._pool_size; }
	void   startWorkers(u32 n) { helper._startWorkers(n); }
	size_t poolThreads() const { return helper._pool.size(); }

	bool zapretReady() const { return helper._zapret_ready.load(); }
	void setZapretReady(bool value) { helper._zapret_ready = value; }
	bool workersStarted() const { return helper._workers_started; }
	void setLastReadyNow() { helper._last_ready = std::chrono::steady_clock::now(); }
	void setLastReadyInPast() { helper._last_ready = std::chrono::steady_clock::now() - ZapretHelper::c_zapret_timeout - std::chrono::seconds(1); }
	void checkZapretLiveness() { helper._checkZapretLiveness(); }

	std::string makeLog(std::string_view text) const { return ZapretHelper::_makeLog(text); }
	std::string makeDoneSignal(std::string_view h) const { return ZapretHelper::_makeDoneSignal(h); }
	std::string makeCheckingSignal(std::string_view h) const { return ZapretHelper::_makeCheckingSignal(h); }
	std::string makeSnapshotChunk(std::string_view k, std::uint64_t seq, size_t i, size_t n, std::string_view d) const
	{
		return ZapretHelper::_makeSnapshotChunk(k, seq, i, n, d);
	}
	std::string makeStatsSignal(size_t q, size_t c, size_t k) const { return ZapretHelper::_makeStatsSignal(q, c, k); }
	std::string makePingSignal(double ms) const { return ZapretHelper::_makePingSignal(ms); }
};

TEST_CASE("isValidHost empty", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK_FALSE(t.isValidHost(""));
}

TEST_CASE("isValidHost digits only (IP)", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK_FALSE(t.isValidHost("1.2.3.4"));
	CHECK_FALSE(t.isValidHost("0"));
}

TEST_CASE("isValidHost separators only", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK_FALSE(t.isValidHost(".:-"));
}

TEST_CASE("isValidHost plain domain", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK(t.isValidHost("google.com"));
	CHECK(t.isValidHost("www.google.com"));
	CHECK(t.isValidHost("example.org"));
}

TEST_CASE("isValidHost mixed letters and digits", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK(t.isValidHost("a1"));
	CHECK(t.isValidHost("1a"));
	CHECK(t.isValidHost("xn--80aswg.xn--p1ai"));
}

TEST_CASE("isValidHost single letter", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK(t.isValidHost("a"));
}

TEST_CASE("isValidHost underscores/hyphens are rejected without letters", "[helper][valid]")
{
	ZapretHelperTest t;
	CHECK_FALSE(t.isValidHost("_-_"));
	CHECK_FALSE(t.isValidHost("123-456"));
}

TEST_CASE("addHost valid host goes to known and queue", "[helper][add]")
{
	ZapretHelperTest t;
	t.addHost("google.com");
	CHECK(t.knownHosts().contains("google.com"));
	CHECK(t.queue().contains("google.com"));
}

TEST_CASE("addHost invalid host is ignored", "[helper][add]")
{
	ZapretHelperTest t;
	t.addHost("1.2.3.4");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("addHost empty host is ignored", "[helper][add]")
{
	ZapretHelperTest t;
	t.addHost("");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("addHost duplicate host does not duplicate", "[helper][add]")
{
	ZapretHelperTest t;
	t.addHost("google.com");
	t.addHost("google.com");
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().size() == 1);
}

TEST_CASE("LIST multiple hosts", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:google.com:youtube.com:discord.com");
	CHECK(t.knownHosts().size() == 3);
	CHECK(t.queue().size() == 3);
	CHECK(t.queue().contains("google.com"));
	CHECK(t.queue().contains("youtube.com"));
	CHECK(t.queue().contains("discord.com"));
}

TEST_CASE("LIST with duplicates keeps unique hosts", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com:b.com:a.com");
	CHECK(t.knownHosts().size() == 2);
	CHECK(t.queue().size() == 2);
}

TEST_CASE("LIST with invalid entries filters them out", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com:1.2.3.4:b.com:444");
	CHECK(t.knownHosts().size() == 2);
	CHECK(t.queue().contains("a.com"));
	CHECK(t.queue().contains("b.com"));
	CHECK_FALSE(t.queue().contains("1.2.3.4"));
	CHECK_FALSE(t.queue().contains("444"));
}

TEST_CASE("LIST with empty tail", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com:b.com:");
	CHECK(t.knownHosts().size() == 2);
	CHECK(t.queue().size() == 2);
}

TEST_CASE("LIST empty", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("LIST re-adds already known host", "[helper][list]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com");
	t.handleMessage("LIST:a.com");
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().size() == 1);
}

TEST_CASE("CHECK adds valid host", "[helper][check]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:google.com");
	CHECK(t.knownHosts().contains("google.com"));
	CHECK(t.queue().contains("google.com"));
}

TEST_CASE("CHECK with invalid host ignored", "[helper][check]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:1.2.3.4");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("CHECK empty ignored", "[helper][check]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("CHECK on a busy host aborts the probe and requeues it", "[helper][check][cancel]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.beginCheck("a.com");
	t.clearQueue();

	// The host is already being probed: the CHECK must not duplicate the
	// queue entry, but it must kill the stale probe and re-probe right after.
	t.handleMessage("CHECK:a.com");
	CHECK(t.queue().empty());
	CHECK(t.pending().contains("a.com"));
	CHECK(t.cancelArmed("a.com"));

	t.endCheck("a.com");
	CHECK(t.queue().contains("a.com"));
	CHECK(t.inCheck().empty());
	CHECK_FALSE(t.pending().contains("a.com"));
	CHECK_FALSE(t.cancelArmed("a.com"));
}

TEST_CASE("ERR on a busy host aborts the probe and requeues it", "[helper][err][cancel]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.beginCheck("a.com");
	t.clearQueue();

	t.handleMessage("ERR:a.com:5");
	CHECK(t.errorStrategy("a.com") == "5");
	CHECK(t.pending().contains("a.com"));
	CHECK(t.cancelArmed("a.com"));

	t.endCheck("a.com");
	CHECK(t.queue().contains("a.com"));
}

TEST_CASE("VALID records valid strategy", "[helper][valid]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:5");
	CHECK(t.valid().contains("google.com"));
	CHECK(t.valid().at("google.com") == "5");
}

TEST_CASE("VALID with empty strategy ignored", "[helper][valid]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:");
	CHECK(t.valid().empty());
}

TEST_CASE("VALID with invalid host ignored", "[helper][valid]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:1.2.3.4:5");
	CHECK(t.valid().empty());
}

TEST_CASE("VALID clears error for the host", "[helper][valid]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:3");
	CHECK(t.errorHosts().contains("google.com"));

	t.handleMessage("VALID:google.com:7");
	CHECK_FALSE(t.errorHosts().contains("google.com"));
	CHECK(t.valid().at("google.com") == "7");
}

TEST_CASE("ERR records strategy", "[helper][err]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:3");
	CHECK(t.errorHosts().contains("google.com"));
	CHECK(t.errorStrategy("google.com") == "3");
}

TEST_CASE("ERR empty strategy recorded as empty string", "[helper][err]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:");
	CHECK(t.errorHosts().contains("google.com"));
	CHECK(t.errorStrategy("google.com").empty());
}

TEST_CASE("ERR with invalid host ignored", "[helper][err]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:1.2.3.4:3");
	CHECK(t.errorHosts().empty());
}

TEST_CASE("ERR overwrites previous strategy", "[helper][err]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:3");
	t.handleMessage("ERR:google.com:9");
	CHECK(t.errorStrategy("google.com") == "9");
}

TEST_CASE("ERR duplicate keeps first/last timestamps (spam-safe)", "[helper][err]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:dup.com:3");
	const auto now = std::chrono::steady_clock::now();
	// Pretend the first report is old so a timestamp overwrite would be visible.
	t.setErrorTimes("dup.com", now - std::chrono::minutes(10), now - std::chrono::minutes(10));
	const auto firstBefore = t.errorHosts().at("dup.com").first;
	const auto lastBefore  = t.errorHosts().at("dup.com").last;

	t.handleMessage("ERR:dup.com:9");
	CHECK(t.errorStrategy("dup.com") == "9");
	CHECK(t.errorHosts().at("dup.com").first == firstBefore);
	CHECK(t.errorHosts().at("dup.com").last == lastBefore);
}

TEST_CASE("unknown prefix ignored", "[helper][unknown]")
{
	ZapretHelperTest t;
	t.handleMessage("FOO:google.com");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
	CHECK(t.valid().empty());
	CHECK(t.errorHosts().empty());
}

TEST_CASE("empty message ignored", "[helper][unknown]")
{
	ZapretHelperTest t;
	t.handleMessage("");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("LIST with empty middle segment", "[helper][list][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com::b.com");
	CHECK(t.knownHosts().size() == 2);
	CHECK(t.queue().contains("a.com"));
	CHECK(t.queue().contains("b.com"));
}

TEST_CASE("LIST with leading empty segments", "[helper][list][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:::a.com");
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().contains("a.com"));
}

TEST_CASE("LIST with all empty segments", "[helper][list][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:::");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("LIST with trailing colon and empty tail", "[helper][list][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("LIST:a.com:b.com:");
	CHECK(t.knownHosts().size() == 2);
	CHECK(t.queue().size() == 2);
}

TEST_CASE("LIST with many hosts", "[helper][list][edge]")
{
	ZapretHelperTest t;
	std::string		 msg = "LIST:";
	for (int i = 0; i < 1'000; ++i)
		msg += std::format("host{}.com:", i);

	t.handleMessage(msg);
	CHECK(t.knownHosts().size() == 1'000);
	CHECK(t.queue().size() == 1'000);
}

TEST_CASE("CHECK with trailing colon", "[helper][check][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:a.com:");
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().contains("a.com"));
}

TEST_CASE("CHECK with middle colon only adds before-colon host", "[helper][check][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:a.com:junk");
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().contains("a.com"));
	CHECK_FALSE(t.queue().contains("junk"));
}

TEST_CASE("VALID without strategy ignored", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com");
	CHECK(t.valid().empty());
}

TEST_CASE("ERR without strategy records empty strategy", "[helper][err][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com");
	CHECK(t.errorHosts().contains("google.com"));
	CHECK(t.errorStrategy("google.com").empty());
}

TEST_CASE("VALID with strategy containing colons keeps rest", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:1:2:3");
	CHECK(t.valid().contains("google.com"));
	CHECK(t.valid().at("google.com") == "1:2:3");
}

TEST_CASE("ERR with strategy containing colons keeps rest", "[helper][err][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:5:6");
	CHECK(t.errorStrategy("google.com") == "5:6");
}

TEST_CASE("VALID with empty strategy ignored", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:");
	CHECK(t.valid().empty());
}

TEST_CASE("lowercase prefix ignored", "[helper][case]")
{
	ZapretHelperTest t;
	t.handleMessage("list:a.com");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("mixed-case prefix ignored", "[helper][case]")
{
	ZapretHelperTest t;
	t.handleMessage("Check:a.com");
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("host with spaces is valid by letter check", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	CHECK(t.isValidHost(" google.com "));
}

TEST_CASE("host with http:// is valid by letter check", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	CHECK(t.isValidHost("http://google.com"));
}

TEST_CASE("host with URL keeps whole string", "[helper][valid][edge]")
{
	ZapretHelperTest t;
	t.handleMessage("CHECK:http://google.com");
	CHECK(t.knownHosts().size() == 1);
}

TEST_CASE("makeLog format", "[helper][format]")
{
	ZapretHelperTest t;
	CHECK(t.makeLog("check a.com") == "LOG:INFO:helper:check a.com");
}

TEST_CASE("makeSnapshotChunk format", "[helper][format]")
{
	ZapretHelperTest t;
	CHECK(t.makeSnapshotChunk("helper_seen", 7, 0, 1, "a.com\nb.com") == "SNAP:helper_seen:7|0|1|a.com\nb.com");
	CHECK(t.makeSnapshotChunk("helper_valid", 8, 1, 3, "c.com=5") == "SNAP:helper_valid:8|1|3|c.com=5");
}

TEST_CASE("makeDoneSignal format", "[helper][format]")
{
	ZapretHelperTest t;
	CHECK(t.makeDoneSignal("a.com") == "STRING:helper_done:a.com");
}

TEST_CASE("makeCheckingSignal format", "[helper][format]")
{
	ZapretHelperTest t;
	CHECK(t.makeCheckingSignal("a.com") == "STRING:helper_checking:a.com");
}

TEST_CASE("idleStep within interval reports seen, does not refill queue", "[helper][idle]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.handleMessage("LIST:b.com");
	CHECK(t.queue().size() == 2);

	t.clearQueue();
	CHECK(t.queue().empty());

	t.setLastRecheckNow();
	t.idleStep();
	CHECK(t.queue().empty());
	CHECK(t.knownHosts().size() == 2);
}

TEST_CASE("idleStep after interval refills queue from known hosts", "[helper][idle]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.addHost("b.com");
	t.clearQueue();

	t.setLastRecheckInPast();
	t.idleStep();
	CHECK(t.queue().size() == 2);
	CHECK(t.queue().contains("a.com"));
	CHECK(t.queue().contains("b.com"));
}

TEST_CASE("idleStep after interval does not duplicate queue entries", "[helper][idle]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.clearQueue();

	t.setLastRecheckInPast();
	t.idleStep();
	t.idleStep();
	CHECK(t.queue().size() == 1);
	CHECK(t.knownHosts().size() == 1);
}

TEST_CASE("idleStep after interval promotes error hosts to known", "[helper][idle]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:a.com:3");
	CHECK_FALSE(t.knownHosts().contains("a.com"));

	t.setLastRecheckInPast();
	t.idleStep();
	CHECK(t.knownHosts().contains("a.com"));
	CHECK(t.queue().contains("a.com"));
}

TEST_CASE("idleStep after interval keeps already known error hosts", "[helper][idle]")
{
	ZapretHelperTest t;
	t.addHost("a.com");
	t.handleMessage("ERR:a.com:3");

	t.clearQueue();
	t.setLastRecheckInPast();
	t.idleStep();
	CHECK(t.knownHosts().size() == 1);
	CHECK(t.queue().size() == 1);
}

TEST_CASE("idleStep empty state does not crash", "[helper][idle]")
{
	ZapretHelperTest t;
	t.setLastRecheckInPast();
	t.idleStep();
	CHECK(t.knownHosts().empty());
	CHECK(t.queue().empty());
}

TEST_CASE("idleStep error host fresh <5min requeues every idleStep", "[helper][idle][error]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:fresh.com:3");
	t.clearQueue();
	t.setLastRecheckNow();
	CHECK(t.queue().empty());

	t.idleStep();
	CHECK(t.queue().contains("fresh.com"));

	t.clearQueue();
	t.idleStep();
	CHECK(t.queue().contains("fresh.com"));
}

TEST_CASE("idleStep error host stale >=5min throttles to 5min", "[helper][idle][error]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:stale.com:3");
	t.clearQueue();
	t.setLastRecheckNow();

	// make it stale: firstSeen 6 min ago, lastQueued 6 min ago
	const auto now = std::chrono::steady_clock::now();
	t.setErrorTimes("stale.com", now - std::chrono::minutes(6), now - std::chrono::minutes(6));

	t.idleStep();
	CHECK(t.queue().contains("stale.com"));

	t.clearQueue();
	t.idleStep();
	CHECK_FALSE(t.queue().contains("stale.com"));

	// after 5min passes: move lastQueued 6 min ago again
	t.setErrorTimes("stale.com", now - std::chrono::minutes(6), now - std::chrono::minutes(6));
	t.idleStep();
	CHECK(t.queue().contains("stale.com"));
}

TEST_CASE("idleStep error host stale does not duplicate when in_check", "[helper][idle][error]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:busy.com:3");
	const auto now = std::chrono::steady_clock::now();
	t.setErrorTimes("busy.com", now - std::chrono::minutes(6), now - std::chrono::minutes(6));
	t.clearQueue();
	t.setLastRecheckNow();

	t.setInCheck("busy.com", true);
	t.idleStep();
	CHECK_FALSE(t.queue().contains("busy.com"));

	t.setInCheck("busy.com", false);
	t.idleStep();
	CHECK(t.queue().contains("busy.com"));
}

TEST_CASE("idleStep fresh error host does not duplicate when in_check", "[helper][idle][error]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:fresh2.com:3");
	t.clearQueue();
	t.setLastRecheckNow();
	t.setInCheck("fresh2.com", true);
	t.idleStep();
	CHECK_FALSE(t.queue().contains("fresh2.com"));
}

namespace
{
	std::filesystem::path writeTempConfig(const std::string& body)
	{
		auto		  path = std::filesystem::temp_directory_path() / std::format("helper_cfg_{}.ini", std::rand());
		std::ofstream out(path);
		out << body;
		out.close();
		return path;
	}
}	 // namespace

TEST_CASE("HelperConfig defaults match legacy constexpr", "[helper][config]")
{
	const auto cfg = HelperConfig::defaults();
	CHECK(cfg.pool_size == 10);
	CHECK(cfg.recheck_interval_min == 10);
	CHECK(cfg.errors_progress_min == 2);
	CHECK(cfg.errors_recheck_sec == 15);
}

TEST_CASE("HelperConfig missing file -> defaults", "[helper][config]")
{
	const auto cfg = HelperConfig::loadFrom("Z:/no/such/dir/setting.config");
	CHECK(cfg.pool_size == 10);
}

TEST_CASE("HelperConfig reads only [HELPER]", "[helper][config]")
{
	const auto path = writeTempConfig("[SYSTEM]\npool_size=99\n[HELPER]\npool_size=7\nrecheck_interval_min=9\n[OTHER]\npool_size=100\n");
	const auto cfg	= HelperConfig::loadFrom(path);
	CHECK(cfg.pool_size == 7);
	CHECK(cfg.recheck_interval_min == 9);
	std::error_code ec;
	std::filesystem::remove(path, ec);
}

TEST_CASE("HelperConfig clamps out-of-range values", "[helper][config]")
{
	const auto path = writeTempConfig("[HELPER]\npool_size=9999\nrecheck_interval_min=1\n");
	const auto cfg	= HelperConfig::loadFrom(path);
	CHECK(cfg.pool_size == 64);
	CHECK(cfg.recheck_interval_min == 5);
	std::error_code ec;
	std::filesystem::remove(path, ec);
}

TEST_CASE("HelperConfig ignores garbage lines", "[helper][config]")
{
	const auto path = writeTempConfig("[HELPER]\nno-equals-here\npool_size=12\n[object Undefined]\npool_size=50\n");
	const auto cfg	= HelperConfig::loadFrom(path);
	// The [object Undefined] header closes [HELPER], so 50 must not win.
	CHECK(cfg.pool_size == 12);
	std::error_code ec;
	std::filesystem::remove(path, ec);
}

TEST_CASE("HelperConfig CONFIG: payload round trip", "[helper][config]")
{
	const auto cfg = HelperConfig::parsePayload("pool_size=8;errors_recheck_sec=45");
	CHECK(cfg.pool_size == 8);
	CHECK(cfg.errors_recheck_sec == 45);

	const std::string msg = cfg.makeMessage();
	CHECK(msg.starts_with("CONFIG:"));
	CHECK(msg.contains("pool_size=8"));
}

TEST_CASE("CONFIG: message updates runtime without restart", "[helper][config]")
{
	ZapretHelperTest t;
	CHECK(t.poolSize() == 10);
	t.handleMessage("CONFIG:pool_size=4;recheck_interval_min=45;errors_recheck_sec=60");
	CHECK(t.poolSize() == 4);
	// Pool is empty in tests (workers start on the first READY), so no thread churn.
	CHECK(t.queue().empty());
}

TEST_CASE("CONFIG: live pool resize with running workers does not hang", "[helper][config]")
{
	ZapretHelperTest t;
	t.startWorkers(2);
	REQUIRE(t.poolThreads() == 2);
	// Queue is empty so workers only wait. Resize must retire them via the
	// pool epoch and start the new generation. Joining threads that wait on
	// !_running deadlocked the main loop and killed the helper on Apply.
	t.handleMessage("CONFIG:pool_size=4;recheck_interval_min=30;errors_recheck_sec=30");
	CHECK(t.poolSize() == 4);
	CHECK(t.poolThreads() == 4);
}

TEST_CASE("CONFIG: clamps garbage, keeps running", "[helper][config]")
{
	ZapretHelperTest t;
	t.handleMessage("CONFIG:pool_size=9999");
	CHECK(t.poolSize() == 64);
}

TEST_CASE("EXHAUSTED records strategy", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	CHECK(t.exhaustedHosts().contains("google.com"));
	CHECK(t.exhaustedStrategy("google.com") == "strategy_29");
}

TEST_CASE("EXHAUSTED with empty strategy ignored", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:");
	CHECK(t.exhaustedHosts().empty());
}

TEST_CASE("EXHAUSTED with invalid host ignored", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:1.2.3.4:strategy_3");
	CHECK(t.exhaustedHosts().empty());
}

TEST_CASE("EXHAUSTED duplicate refreshes strategy", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:strategy_3");
	t.handleMessage("EXHAUSTED:google.com:direct");
	CHECK(t.exhaustedStrategy("google.com") == "direct");
}

TEST_CASE("EXHAUSTED clears valid mark", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:7");
	REQUIRE(t.valid().contains("google.com"));

	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	CHECK_FALSE(t.valid().contains("google.com"));
	CHECK(t.exhaustedHosts().contains("google.com"));
}

TEST_CASE("VALID clears exhausted mark (packet-level recovery)", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	REQUIRE(t.exhaustedHosts().contains("google.com"));

	t.handleMessage("VALID:google.com:7");
	CHECK(t.exhaustedHosts().empty());
	CHECK(t.valid().at("google.com") == "7");
}

TEST_CASE("EXHAUSTED clears an existing error mark", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:google.com:strategy_3");
	REQUIRE(t.errorHosts().contains("google.com"));

	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	CHECK_FALSE(t.errorHosts().contains("google.com"));
	CHECK(t.exhaustedHosts().contains("google.com"));
}

TEST_CASE("ERR on an exhausted host is ignored (terminal)", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	REQUIRE(t.exhaustedHosts().contains("google.com"));

	t.handleMessage("ERR:google.com:strategy_3");
	CHECK(t.errorHosts().empty());
	CHECK(t.exhaustedHosts().contains("google.com"));
}

TEST_CASE("VALID clears exhausted, a later ERR records again", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:google.com:strategy_29");
	REQUIRE(t.exhaustedHosts().contains("google.com"));

	t.handleMessage("VALID:google.com:7");
	REQUIRE(t.exhaustedHosts().empty());

	t.handleMessage("ERR:google.com:strategy_3");
	CHECK(t.errorHosts().contains("google.com"));
	CHECK(t.exhaustedHosts().empty());
}

TEST_CASE("exhausted hosts recheck on the stale-error interval", "[helper][exhausted]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:stale.com:strategy_1");
	t.handleMessage("EXHAUSTED:fresh.com:strategy_1");
	REQUIRE(t.exhaustedHosts().size() == 2);

	t.clearQueue();
	t.setLastRecheckNow();
	const auto past = std::chrono::steady_clock::now() - std::chrono::hours(1);
	t.setExhaustedTimes("stale.com", past, past);
	t.idleStep();

	CHECK(t.queue().contains("stale.com"));
	CHECK_FALSE(t.queue().contains("fresh.com"));
}

TEST_CASE("unjudged: fresh probe is not promoted", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.probedAt()["a.com"] = std::chrono::steady_clock::now();
	t.refreshUnjudged();
	CHECK(t.unjudgedHosts().empty());
}

TEST_CASE("unjudged: stale probe is promoted and sticky", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.probedAt()["a.com"] = std::chrono::steady_clock::now() - std::chrono::seconds(3'600);
	t.refreshUnjudged();
	CHECK(t.unjudgedHosts().contains("a.com"));

	// Sticky: a second refresh must not drop the mark on its own.
	t.refreshUnjudged();
	CHECK(t.unjudgedHosts().contains("a.com"));
}

TEST_CASE("unjudged: a probe after an error demotes the stale error", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:a.com:direct");
	REQUIRE(t.errorHosts().size() == 1);

	// A new probe completed after the error and produced no verdict: the error's
	// strategy is stale (lua moved the host to the next strategy), so the host
	// is honestly waiting for a verdict again — and the outer autopick can
	// settle instead of waiting on an error no probe can clear.
	t.probedAt()["a.com"] = std::chrono::steady_clock::now();
	t.refreshUnjudged();

	CHECK(t.errorHosts().empty());
	REQUIRE(t.unjudgedHosts().contains("a.com"));
}

TEST_CASE("unjudged: an error with no probe since stays an error", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.handleMessage("ERR:a.com:direct");
	t.refreshUnjudged();

	CHECK(t.errorHosts().size() == 1);
	CHECK(t.errorStrategy("a.com") == "direct");
	CHECK(t.unjudgedHosts().empty());
}

TEST_CASE("unjudged: VALID drops unjudged and probe marks", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.probedAt()["a.com"] = std::chrono::steady_clock::now() - std::chrono::seconds(3'600);
	t.refreshUnjudged();
	REQUIRE(t.unjudgedHosts().contains("a.com"));

	t.handleMessage("VALID:a.com:direct");
	CHECK(t.unjudgedHosts().empty());
	CHECK(t.probedAt().empty());
}

TEST_CASE("unjudged: ERR drops probe mark even on an exhausted host", "[helper][unjudged]")
{
	ZapretHelperTest t;
	t.handleMessage("EXHAUSTED:b.com:strategy_3");
	t.probedAt()["b.com"] = std::chrono::steady_clock::now() - std::chrono::seconds(3'600);
	t.refreshUnjudged();
	// b.com is already terminal, so refresh must not promote it.
	CHECK(t.unjudgedHosts().empty());

	t.handleMessage("ERR:b.com:strategy_3");
	CHECK(t.unjudgedHosts().empty());
	CHECK(t.probedAt().empty());
}

TEST_CASE("ERR after VALID moves the host back to error", "[helper][valid][err]")
{
	ZapretHelperTest t;
	t.handleMessage("VALID:google.com:strategy_7");
	t.handleMessage("ERR:google.com:strategy_3");

	// The helper stores the last verdict lua sent: a later ERR is a verdict
	// and owns the host. The error entry keeps being pumped until the next
	// VALID/EXHAUSTED, no hidden grace window.
	CHECK(t.valid().empty());
	REQUIRE(t.errorHosts().contains("google.com"));
	CHECK(t.errorStrategy("google.com") == "strategy_3");
	CHECK(t.unjudgedHosts().empty());
}

TEST_CASE("makeStatsSignal format", "[helper][stats]")
{
	ZapretHelperTest t;
	CHECK(t.makeStatsSignal(47, 20, 200) == "LATEST:helper_stats:47|20|200");
	CHECK(t.makeStatsSignal(0, 0, 0) == "LATEST:helper_stats:0|0|0");
}

TEST_CASE("makePingSignal format", "[helper][ipc]")
{
	// New protocol field: probe latency for the UI "отклик" metric.
	ZapretHelperTest t;
	CHECK(t.makePingSignal(21.4) == "LATEST:zapret_ping:21");
	CHECK(t.makePingSignal(0.0) == "LATEST:zapret_ping:0");
	CHECK(t.makePingSignal(513.9) == "LATEST:zapret_ping:514");
}

TEST_CASE("isTerminalError resolve-fail is terminal", "[helper][terminal]")
{
	CHECK(CurlClient::isTerminalError(CURLE_COULDNT_RESOLVE_HOST));
}

TEST_CASE("isTerminalError later failures keep hunting", "[helper][terminal]")
{
	CHECK_FALSE(CurlClient::isTerminalError(CURLE_OK));
	CHECK_FALSE(CurlClient::isTerminalError(CURLE_COULDNT_CONNECT));
	CHECK_FALSE(CurlClient::isTerminalError(CURLE_OPERATION_TIMEDOUT));
	CHECK_FALSE(CurlClient::isTerminalError(CURLE_SSL_CONNECT_ERROR));
}

TEST_CASE("isVideoHost covers both youtube video zones", "[helper][video]")
{
	// Every form of the family: modern cells, the manifest (no cell marker),
	// the regional c.youtube.com aliases and the legacy lscache naming.
	CHECK(CurlClient::isVideoHost("r2---sn-gxuo03g-ig3s.googlevideo.com"));
	CHECK(CurlClient::isVideoHost("rr1---sn-4g5ednrl.googlevideo.com"));
	CHECK(CurlClient::isVideoHost("manifest.googlevideo.com"));
	CHECK(CurlClient::isVideoHost("redirector.c.googlevideo.com"));
	CHECK(CurlClient::isVideoHost("rr4---sn-aj5goc-5j.c.youtube.com"));
	CHECK(CurlClient::isVideoHost("cache1.c.youtube.com"));
	CHECK(CurlClient::isVideoHost("o-o.preferred.sn-qxo7sn7s.v22.lscache5.c.youtube.com"));
}

TEST_CASE("isVideoHost keeps site, api and foreign caches out", "[helper][video]")
{
	// Site, API and images, plus the caches of other Google products: the
	// same cell naming there must not join the video family.
	CHECK_FALSE(CurlClient::isVideoHost("googlevideo.com"));
	CHECK_FALSE(CurlClient::isVideoHost("www.youtube.com"));
	CHECK_FALSE(CurlClient::isVideoHost("youtubei.googleapis.com"));
	CHECK_FALSE(CurlClient::isVideoHost("yt3.ggpht.com"));
	CHECK_FALSE(CurlClient::isVideoHost("beacons.gvt2.com"));
	CHECK_FALSE(CurlClient::isVideoHost("r1---sn-045oxu-0456.gvt1.com"));
	CHECK_FALSE(CurlClient::isVideoHost("sn-npoe7nl6.c.docs.google.com"));
}

TEST_CASE("READY wakes the helper and starts the pool once", "[helper][ready]")
{
	ZapretHelperTest t;
	HelperConfig	 cfg;
	cfg.pool_size = 2;
	t.applyConfig(cfg);

	CHECK_FALSE(t.zapretReady());
	CHECK_FALSE(t.workersStarted());
	CHECK(t.poolThreads() == 0);

	t.handleMessage("READY:zapret");

	CHECK(t.zapretReady());
	CHECK(t.workersStarted());
	CHECK(t.poolThreads() == 2);

	// Repeated heartbeats must not spawn a second pool.
	t.handleMessage("READY:zapret");
	CHECK(t.poolThreads() == 2);
}

TEST_CASE("liveness: heartbeat keeps host work running", "[helper][ready]")
{
	ZapretHelperTest t;
	t.setZapretReady(true);
	t.setLastReadyNow();
	t.addHost("a.com");

	t.checkZapretLiveness();

	CHECK(t.zapretReady());
	CHECK_FALSE(t.queue().empty());
}

TEST_CASE("liveness: a minute of silence suspends host work", "[helper][ready]")
{
	ZapretHelperTest t;
	t.setZapretReady(true);
	t.addHost("a.com");
	REQUIRE_FALSE(t.queue().empty());

	t.setLastReadyInPast();
	t.checkZapretLiveness();

	CHECK_FALSE(t.zapretReady());
	CHECK(t.queue().empty());
	// Seen is preserved: the host stays known, only the work queue is dropped.
	CHECK(t.knownHosts().contains("a.com"));
}
