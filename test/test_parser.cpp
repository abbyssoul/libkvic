/*
*  Copyright (C) Ivan Ryabov - All Rights Reserved
*
*  Unauthorized copying of this file, via any medium is strictly prohibited.
*  Proprietary and confidential.
*
*  Written by Ivan Ryabov <abbyssoul@gmail.com>
*/
/*******************************************************************************
 * kvic Unit Test Suit
 *	@file test/test_parser.cpp
 *	@brief		Test suit for kvic::Parser
 ******************************************************************************/
#include "kvic/kvic.hpp"    // Class being tested.

#include <solace/output_utils.hpp>

#include <gtest/gtest.h>

#include <type_traits>

using namespace kvic;


TEST(Parser, parse_empty_string) {
	ASSERT_TRUE(parseConfig("").isOk());
}

TEST(Parser, parse_key_no_value) {
	ASSERT_TRUE(parseConfig("some_key: \n").isOk());
}

TEST(Parser, parse_single_key) {
	auto r = parseConfig("some_key: value1");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("some_key"), Solace::StringView{"value1"});
}

TEST(Parser, parse_key_with_space) {
	auto r = parseConfig("key name : value1");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key name"), Solace::StringView{"value1"});
}


TEST(Parser, no_empty_keys) {
	auto r = parseConfig(" : value1");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_FALSE(config.has(""));
	EXPECT_FALSE(config.has(" "));
}


TEST(Parser, parse_repeated_key) {
	auto r = parseConfig("key:value1\nkey:value2\nkey:value3\n");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key"), Solace::StringView{"value3"});
}


TEST(Parser, empty_lines_ignored) {
	auto r = parseConfig("key:value1\n\nkey2:value2\nkey 3: some value 3");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key"),	Solace::StringView{"value1"});
	EXPECT_EQ(config.get("key2"),	Solace::StringView{"value2"});
	EXPECT_EQ(config.get("key 3"),	Solace::StringView{"some value 3"});
}


TEST(Parser, skip_comments) {
	auto r = parseConfig("; comments\nkey :some value 3");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key"),	Solace::StringView{"some value 3"});
}

TEST(Parser, skip_comments_comment_and_key_whitespaces) {
	auto r = parseConfig("  ; comments\n; other comment;\n key :some value 3");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key"),	Solace::StringView{"some value 3"});
}

TEST(Parser, values_with_trailing_comments) {
	auto r = parseConfig("\nkey :some value 3 ; comments");
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key"),	Solace::StringView{"some value 3"});
}

TEST(Parser, custom_syntax) {
	auto r = parseConfig("key1=some; value=nnn # \n", Syntax{"=", ";", "#"});
	ASSERT_TRUE(r.isOk());

	auto const config = *r;
	EXPECT_EQ(config.get("key1"),	Solace::StringView{"some"});
	EXPECT_EQ(config.get("value"),	Solace::StringView{"nnn"});
}


TEST(Parser, record_without_separator_is_an_error) {
	EXPECT_TRUE(parseConfig("key: value\njust some words\n").isError());
}

TEST(Parser, separator_is_searched_within_its_record) {
	// The old parser searched past the end of a record for a separator, so this parsed as key "a\nb".
	auto const r = parseConfig("a\nb: c");
	ASSERT_TRUE(r.isError());
	EXPECT_EQ(static_cast<int>(ConfigError::MissingSeparator), r.getError().value());
}

TEST(Parser, iterates_records_in_order) {
	auto const r = parseConfig("; header\nb: 2\n\na: 1 ; c\nb: 3\n");
	ASSERT_TRUE(r.isOk());

	Solace::StringView const keys[] = {"b", "a", "b"};
	Solace::StringView const values[] = {"2", "1", "3"};
	auto i = 0;
	for (auto const& entry : *r) {
		ASSERT_LT(i, 3);
		EXPECT_EQ(keys[i], entry.key);
		EXPECT_EQ(values[i], entry.value);
		++i;
	}
	EXPECT_EQ(3, i);
	EXPECT_EQ(3U, (*r).size());
}

TEST(Parser, empty_config_has_no_records) {
	auto const r = parseConfig("\n; only a comment\n\n");
	ASSERT_TRUE(r.isOk());
	EXPECT_TRUE((*r).empty());
	EXPECT_EQ(0U, (*r).size());
}

TEST(Parser, values_point_into_the_text) {
	auto const text = Solace::StringView{"key: value"};
	auto const r = parseConfig(text);
	ASSERT_TRUE(r.isOk());

	auto const value = (*r).get("key");
	ASSERT_TRUE(value.isSome());
	EXPECT_EQ(text.data() + 5, (*value).data());
}

TEST(Parser, crlf_records) {
	auto const r = parseConfig("key: value\r\nother: 2\r\n");
	ASSERT_TRUE(r.isOk());
	EXPECT_EQ((*r).get("key"), Solace::StringView{"value"});
	EXPECT_EQ((*r).get("other"), Solace::StringView{"2"});
}

TEST(Parser, typed_values) {
	auto const r = parseConfig("threads: 4\nratio: 0.5\nverbose: yes\nname: kvic\n");
	ASSERT_TRUE(r.isOk());
	auto const config = *r;

	auto const threads = config.getAs<Solace::uint32>("threads");
	ASSERT_TRUE(threads.isOk());
	EXPECT_EQ(4U, *threads);

	auto const ratio = config.getAs<Solace::float64>("ratio");
	ASSERT_TRUE(ratio.isOk());
	EXPECT_DOUBLE_EQ(0.5, *ratio);

	auto const verbose = config.getAs<bool>("verbose");
	ASSERT_TRUE(verbose.isOk());
	EXPECT_TRUE(*verbose);

	EXPECT_TRUE(config.getAs<Solace::uint32>("name").isError());

	auto const missing = config.getAs<Solace::uint32>("missing");
	ASSERT_TRUE(missing.isError());
	EXPECT_EQ(ErrorCategory, missing.getError().domain());
	EXPECT_EQ(static_cast<int>(ConfigError::NoSuchKey), missing.getError().value());
}

TEST(Parser, config_is_a_trivially_copyable_view) {
	static_assert(std::is_trivially_copyable_v<Config>);
	static_assert(std::is_trivially_copyable_v<Config::Iterator>);
	static_assert(std::is_trivially_copyable_v<Entry>);
	static_assert(!std::is_copy_constructible_v<ConfigFile>);
	static_assert(std::is_nothrow_move_constructible_v<ConfigFile>);
}
