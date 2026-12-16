#include <catch2/catch_test_macros.hpp>

import std;
import unblock.changelog;

// The release note arrives as Markdown; the card keeps only the headline block
// (the "#" line with its lead paragraphs) and leaves the sections to GitHub.

TEST_CASE("Changelog: only the release headline block reaches the card", "[changelog]")
{
	const std::string json =
		R"([{"tag_name":"v1.2.3","name":"Unblock 1.2.3","published_at":"2026-11-24T11:09:50Z","body":"# Headline\n\nLead paragraph.\n\n---\n\n## Section\n\n- bullet one\n- bullet two\n"}])";

	const auto releases = parseReleases(json, 5);

	REQUIRE(releases.size() == 1);
	CHECK(releases.front().body == "# Headline\n\nLead paragraph.");
}

TEST_CASE("Changelog: a sub-heading alone also ends the headline block", "[changelog]")
{
	const std::string json = R"([{"tag_name":"v1","body":"# Head\n\nIntro.\n\n## Section\n\ntext\n"}])";

	const auto releases = parseReleases(json, 5);

	REQUIRE(releases.size() == 1);
	CHECK(releases.front().body == "# Head\n\nIntro.");
}

TEST_CASE("Changelog: a note without sections is kept whole", "[changelog]")
{
	const std::string json = R"([{"tag_name":"v1","body":"Just a line with no sections.\nSecond line.\n"}])";

	const auto releases = parseReleases(json, 5);

	REQUIRE(releases.size() == 1);
	CHECK(releases.front().body == "Just a line with no sections.\nSecond line.");
}
