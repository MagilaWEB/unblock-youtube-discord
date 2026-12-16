#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

import std;
import unblock;
import unblock.helper_state;

namespace
{
	std::unordered_set<std::string> makeSet(std::initializer_list<const char*> items)
	{
		std::unordered_set<std::string> out;
		for (auto* item : items)
			out.emplace(item);
		return out;
	}
}	 // namespace

TEST_CASE("judgeAutoRound empty list never wins", "[auto][judge]")
{
	CHECK_FALSE(judgeAutoRound(0, 0));
}

TEST_CASE("judgeAutoRound no exhausted wins", "[auto][judge]")
{
	CHECK(judgeAutoRound(0, 1));
	CHECK(judgeAutoRound(0, 10));
}

TEST_CASE("judgeAutoRound 10 percent exhausted still wins", "[auto][judge]")
{
	// The share is taken over the whole standard list, not the judged subset.
	CHECK(judgeAutoRound(1, 10));
	CHECK(judgeAutoRound(2, 20));
}

TEST_CASE("judgeAutoRound over 10 percent exhausted loses", "[auto][judge]")
{
	CHECK_FALSE(judgeAutoRound(2, 10));
	CHECK_FALSE(judgeAutoRound(1, 3));
}

TEST_CASE("autoRoundDeadExceeded fail-fast", "[auto][judge]")
{
	CHECK_FALSE(autoRoundDeadExceeded(0, 0));
	CHECK_FALSE(autoRoundDeadExceeded(0, 10));
	CHECK_FALSE(autoRoundDeadExceeded(1, 10));
	CHECK(autoRoundDeadExceeded(2, 10));
	CHECK(autoRoundDeadExceeded(1, 3));
}

TEST_CASE("autoRoundSettled empty never settles", "[auto][settle]")
{
	CHECK_FALSE(autoRoundSettled({}, makeSet({ "a.com" }), {}, {}));
}

TEST_CASE("autoRoundSettled waits for every host", "[auto][settle]")
{
	const auto expected = makeSet({ "a.com", "b.com" });
	CHECK_FALSE(autoRoundSettled(expected, makeSet({ "a.com" }), {}, {}));
	CHECK_FALSE(autoRoundSettled(expected, {}, makeSet({ "a.com" }), {}));
	CHECK_FALSE(autoRoundSettled(expected, {}, {}, makeSet({ "a.com" })));
	CHECK(autoRoundSettled(expected, makeSet({ "a.com" }), makeSet({ "b.com" }), {}));
	CHECK(autoRoundSettled(expected, makeSet({ "a.com", "b.com" }), {}, {}));
}

TEST_CASE("autoRoundSettled unjudged host counts as terminal", "[auto][settle]")
{
	const auto expected = makeSet({ "a.com", "b.com" });
	CHECK_FALSE(autoRoundSettled(expected, {}, {}, makeSet({ "a.com" })));
	CHECK(autoRoundSettled(expected, {}, {}, makeSet({ "a.com", "b.com" })));
}

TEST_CASE("autoRoundSettled waits while a host is still being judged", "[auto][settle]")
{
	const auto expected = makeSet({ "a.com", "b.com" });

	// b.com failed one strategy (ERR) and is still walking this config's ladder:
	// it is in none of the terminal sets, so the round keeps waiting instead of
	// rejecting a working config on a host that has not finished its test.
	CHECK_FALSE(autoRoundSettled(expected, makeSet({ "a.com" }), {}, {}));

	// Once b.com exhausts the ladder (or a probe with no verdict demotes it to
	// unjudged), the round settles.
	CHECK(autoRoundSettled(expected, makeSet({ "a.com" }), makeSet({ "b.com" }), {}));
	CHECK(autoRoundSettled(expected, makeSet({ "a.com" }), {}, makeSet({ "b.com" })));
}

TEST_CASE("autoRoundConfirmed needs efficiency and coverage", "[auto][judge]")
{
	// 9 of 10 judged, all valid: 90% coverage, 100% efficiency.
	CHECK(autoRoundConfirmed(9, 0, 0, 10));

	// Too little of the standard list is judged yet: wait.
	CHECK_FALSE(autoRoundConfirmed(8, 0, 0, 10));
	CHECK_FALSE(autoRoundConfirmed(15, 0, 0, 20));

	// 18 of 20 judged, 17 valid, 1 exhausted: 94.4% efficiency.
	CHECK(autoRoundConfirmed(17, 0, 1, 20));

	// 16 valid of 18 judged (1 error + 1 exhausted): 88.9% - below 92%.
	CHECK_FALSE(autoRoundConfirmed(16, 1, 1, 20));

	// Exactly 92% at enough coverage still confirms.
	CHECK(autoRoundConfirmed(23, 0, 2, 27));

	// No judged hosts or an empty list never confirms.
	CHECK_FALSE(autoRoundConfirmed(0, 0, 0, 10));
	CHECK_FALSE(autoRoundConfirmed(0, 0, 0, 0));
}

TEST_CASE("isHelperHostName mirrors helper filter", "[auto][hostname]")
{
	CHECK(isHelperHostName("google.com"));
	CHECK(isHelperHostName("a1"));
	CHECK_FALSE(isHelperHostName("1.2.3.4"));
	CHECK_FALSE(isHelperHostName(""));
	CHECK_FALSE(isHelperHostName("8080"));
}

TEST_CASE("parseHelperStats full", "[auto][stats]")
{
	const auto stats = parseHelperStats("47|20|200");
	REQUIRE(stats.has_value());
	CHECK(stats->queued == 47);
	CHECK(stats->in_check == 20);
	CHECK(stats->known == 200);
}

TEST_CASE("parseHelperStats zeros", "[auto][stats]")
{
	const auto stats = parseHelperStats("0|0|0");
	REQUIRE(stats.has_value());
	CHECK(stats->queued == 0);
	CHECK(stats->in_check == 0);
	CHECK(stats->known == 0);
}

TEST_CASE("parseHelperStats garbage rejected", "[auto][stats]")
{
	CHECK_FALSE(parseHelperStats("").has_value());
	CHECK_FALSE(parseHelperStats("47|20").has_value());
	CHECK_FALSE(parseHelperStats("47|20|x").has_value());
	CHECK_FALSE(parseHelperStats("47||200").has_value());
	CHECK_FALSE(parseHelperStats("47|20|200|1").has_value());
}

TEST_CASE("helper checking done grace keeps host visible", "[auto][helper]")
{
	using namespace std::chrono;

	HelperCheckingTracker checking;
	const auto			  start = steady_clock::now();

	checking.checkingEdge("a.test", start);
	checking.doneEdge("a.test", false, start);

	// The terminal verdict snapshot trails DONE by up to one helper tick: the
	// host must survive the gap instead of blinking out of the checking list.
	CHECK(checking.visible(start + milliseconds(500)) == std::vector<std::string>{ "a.test" });
	CHECK(checking.visible(start + milliseconds(1'500)).empty());
}

TEST_CASE("helper checking terminal done and verdict clear grace", "[auto][helper]")
{
	using namespace std::chrono;

	HelperCheckingTracker checking;
	const auto			  start = steady_clock::now();

	checking.checkingEdge("done.test", start);
	checking.doneEdge("done.test", true, start);
	CHECK(checking.visible(start).empty());

	checking.checkingEdge("verdict.test", start);
	checking.doneEdge("verdict.test", false, start);
	checking.verdict("verdict.test");
	CHECK(checking.visible(start).empty());
}

TEST_CASE("helper checking recheck cancels done grace", "[auto][helper]")
{
	using namespace std::chrono;

	HelperCheckingTracker checking;
	const auto			  start = steady_clock::now();

	checking.checkingEdge("recheck.test", start);
	checking.doneEdge("recheck.test", false, start);
	checking.checkingEdge("recheck.test", start + milliseconds(200));

	// A fresh checking edge is live activity again: the host must not expire
	// with the previous DONE grace.
	CHECK(checking.visible(start + milliseconds(1'200)) == std::vector<std::string>{ "recheck.test" });
}

TEST_CASE("strategyUsesTcpTimestamps detects ts fooling", "[auto][tcp]")
{
	CHECK(strategyUsesTcpTimestamps({ "--dpi-desync-fooling=ts" }));
	CHECK(strategyUsesTcpTimestamps({ "--dpi-desync-fooling=badsum,ts" }));
	CHECK(strategyUsesTcpTimestamps({ "--filter-tcp=443 --dpi-desync=fake --dpi-desync-fooling=ts,datanoack" }));

	// zapret2 lua fooling.
	CHECK(strategyUsesTcpTimestamps({ "--lua-desync=fake:blob=fake_default_tls:tcp_ts=-600000" }));
	CHECK(strategyUsesTcpTimestamps({ "--lua-desync=fakedsplit:tcp_ts_up" }));
}

TEST_CASE("strategyUsesTcpTimestamps ignores unrelated strategies", "[auto][tcp]")
{
	CHECK_FALSE(strategyUsesTcpTimestamps({}));
	CHECK_FALSE(strategyUsesTcpTimestamps({ "--dpi-desync=fake --dpi-desync-fooling=badsum" }));
	CHECK_FALSE(strategyUsesTcpTimestamps({ "--dpi-desync=fake --dpi-desync-fooling=md5sig" }));
	CHECK_FALSE(strategyUsesTcpTimestamps({ "--lua-desync=multisplit:pos=1" }));
	// `ts` must be a whole fooling token, not a prefix of another method.
	CHECK_FALSE(strategyUsesTcpTimestamps({ "--dpi-desync-fooling=tsx" }));
}

TEST_CASE("parseStrategyLadder parses weight and speed", "[auto][ladder]")
{
	// Lua IPC field: "N=w,v;..." -> strategy_N -> {weight, speed}.
	const auto ladder = parseStrategyLadder("7=9.78,525312;3=2.00,0;12=0.50,102400");
	REQUIRE(ladder.size() == 3);
	CHECK(ladder.at("strategy_7").weight == Catch::Approx(9.78));
	CHECK(ladder.at("strategy_7").speed == Catch::Approx(525312.0));
	CHECK(ladder.at("strategy_3").weight == Catch::Approx(2.0));
	CHECK(ladder.at("strategy_3").speed == Catch::Approx(0.0));
	CHECK(ladder.at("strategy_12").speed == Catch::Approx(102400.0));

	// The score is signed: failed strategies go negative and their weight
	// must survive the wire instead of collapsing into an unrated zero.
	const auto signed_ladder = parseStrategyLadder("7=-1.25,0;3=0.00,1024");
	REQUIRE(signed_ladder.size() == 2);
	CHECK(signed_ladder.at("strategy_7").weight == Catch::Approx(-1.25));
	CHECK(signed_ladder.at("strategy_3").weight == Catch::Approx(0.0));
}

TEST_CASE("parseStrategyLadder skips malformed entries", "[auto][ladder]")
{
	CHECK(parseStrategyLadder("").empty());
	CHECK(parseStrategyLadder("7=9.78").empty());	  // no comma
	CHECK(parseStrategyLadder("x=1.0,2").empty());	  // non-numeric strategy
	CHECK(parseStrategyLadder("7=9.78,5;garbage;3=1.0,2").size() == 2);
}

TEST_CASE("parseReleases extracts tag, name, date and body", "[changelog]")
{
	const std::string json = R"([
		{"tag_name":"v1.11.0","name":"Release 1.11.0","published_at":"2026-01-02T10:00:00Z","body":"Line one\nLine two"},
		{"tag_name":"v1.10.5","name":"Fix","published_at":"2025-12-01T00:00:00Z","body":"Only"}
	])";

	const auto releases = parseReleases(json, 5);
	REQUIRE(releases.size() == 2);
	CHECK(releases[0].tag == "v1.11.0");
	CHECK(releases[0].name == "Release 1.11.0");
	CHECK(releases[0].date == "2026-01-02T10:00:00Z");
	CHECK(releases[0].body == "Line one\nLine two");
	CHECK(releases[1].tag == "v1.10.5");
}

TEST_CASE("parseReleases honours the limit", "[changelog]")
{
	std::string json = "[";
	for (int i = 0; i < 6; ++i)
		json += std::format(R"({{"tag_name":"v{}","name":"n{}","published_at":"d","body":""}},)", i, i);
	json += "]";

	CHECK(parseReleases(json, 5).size() == 5);
	CHECK(parseReleases(json, 2).size() == 2);
}

TEST_CASE("parseReleases unescapes quotes and unicode", "[changelog]")
{
	const std::string json	   = R"([{"tag_name":"v1","name":"\u00abТест\u00bb \"x\"","published_at":"d","body":""}])";
	const auto		  releases = parseReleases(json);
	REQUIRE(releases.size() == 1);
	CHECK(releases[0].name == "«Тест» \"x\"");
}

TEST_CASE("parseReleases rejects empty or garbage input", "[changelog]")
{
	CHECK(parseReleases("").empty());
	CHECK(parseReleases("not json at all").empty());
	CHECK(parseReleases("{}").empty());
}

TEST_CASE("changelog cache round-trips entries and timestamp", "[changelog]")
{
	const std::vector<ChangelogEntry> entries{
		{ "v1.11.0", "Release 1.11.0", "2026-01-02T10:00:00Z", "line one\nline two" },
		{ "v1.10.5",			"Fix", "2025-12-01T00:00:00Z",					 "" },
	};

	const std::string text	 = serializeChangelog(1'700'000'000, entries);
	const auto		  parsed = parseChangelogCache(text);
	REQUIRE(parsed.has_value());
	CHECK(parsed->first == 1'700'000'000);
	CHECK(parsed->second == entries);
}

TEST_CASE("changelog cache rejects non-cache text", "[changelog]")
{
	CHECK_FALSE(parseChangelogCache("random text").has_value());
	CHECK_FALSE(parseChangelogCache("").has_value());
}
