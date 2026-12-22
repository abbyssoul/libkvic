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

#include <solace/mutableMemoryView.hpp>
#include <solace/output_utils.hpp>

#include <gtest/gtest.h>

#include <cstdio>  // std::remove
#include <cstring>  // strlen
#include <string>

#include <fcntl.h>
#include <unistd.h>


using namespace kvic;


namespace {

constexpr char const* ConfigText = "name: kvic\n; comment line\ncount: 3 ; trailing comment\n";

/// A temporary file with the given content, removed at the end of the test.
struct TempFile {
	explicit TempFile(char const* content) {
		auto const fd = mkstemp(path);
		EXPECT_NE(-1, fd);
		auto const size = strlen(content);
		EXPECT_EQ(static_cast<ssize_t>(size), write(fd, content, size));
		close(fd);
	}

	~TempFile() { std::remove(path); }

	char path[32] = "/tmp/kvic_test_XXXXXX";
};

}  // anonymous namespace


TEST(FileParser, parsesRegularFile) {
	auto const file = TempFile{ConfigText};

	auto maybeConfig = parseConfigFile(Solace::StringView{file.path});
	ASSERT_TRUE(maybeConfig.isOk());

	auto const& config = *maybeConfig;
	EXPECT_EQ(config.get("name"), Solace::StringView{"kvic"});
	EXPECT_EQ(config.get("count"), Solace::StringView{"3"});
	EXPECT_FALSE(config.has("comment line"));
}

TEST(FileParser, fileNameNeedNotBeNulTerminated) {
	auto const file = TempFile{ConfigText};
	auto const name = std::string{file.path} + "-not-part-of-the-name";

	auto const nameSize = static_cast<Solace::StringView::size_type>(strlen(file.path));
	auto maybeConfig = parseConfigFile(Solace::StringView{name.data(), nameSize});
	ASSERT_TRUE(maybeConfig.isOk());
	EXPECT_TRUE(maybeConfig.unwrap().has("name"));
}

TEST(FileParser, parsesEmptyFile) {
	auto const file = TempFile{""};

	auto maybeConfig = parseConfigFile(Solace::StringView{file.path});
	ASSERT_TRUE(maybeConfig.isOk());
	EXPECT_FALSE(maybeConfig.unwrap().has("name"));
}

namespace {

/// A pipe filled with the given content and closed for writing.
struct FilledPipe {
	explicit FilledPipe(std::string const& content) {
		EXPECT_EQ(0, pipe(fds));
		EXPECT_EQ(static_cast<ssize_t>(content.size()), write(fds[1], content.data(), content.size()));
		close(fds[1]);
	}

	~FilledPipe() { close(fds[0]); }

	int fds[2];
};

std::string makeLargeConfig() {
	auto content = std::string{};
	for (int i = 0; i < 1000; ++i) {
		content += "key" + std::to_string(i) + ": value" + std::to_string(i) + "\n";
	}
	return content;
}

}  // anonymous namespace


TEST(FileParser, readsPipeIntoCallerBuffer) {
	auto const content = makeLargeConfig();
	auto const pipe = FilledPipe{content};

	static char buffer[32 * 1024];
	auto maybeConfig = readConfig(pipe.fds[0], Solace::wrapMemory(buffer));
	ASSERT_TRUE(maybeConfig.isOk());

	auto const config = *maybeConfig;
	EXPECT_EQ(config.get("key0"), Solace::StringView{"value0"});
	EXPECT_EQ(config.get("key999"), Solace::StringView{"value999"});
	EXPECT_EQ(buffer, config.text().data());
}

TEST(FileParser, readsStreamThatFillsTheBufferExactly) {
	auto const pipe = FilledPipe{"a: 1\n"};

	char buffer[5];
	auto maybeConfig = readConfig(pipe.fds[0], Solace::wrapMemory(buffer));
	ASSERT_TRUE(maybeConfig.isOk());
	EXPECT_EQ((*maybeConfig).get("a"), Solace::StringView{"1"});
}

TEST(FileParser, streamLargerThanTheBufferIsAnError) {
	auto const pipe = FilledPipe{makeLargeConfig()};

	char buffer[4096];
	auto maybeConfig = readConfig(pipe.fds[0], Solace::wrapMemory(buffer));
	ASSERT_TRUE(maybeConfig.isError());
	EXPECT_EQ(static_cast<int>(ConfigError::BufferTooSmall), maybeConfig.getError().value());
}

TEST(FileParser, pipeCanNotBeMapped) {
	auto const pipe = FilledPipe{"a: 1\n"};
	EXPECT_TRUE(parseConfigFile(pipe.fds[0]).isError());
}

TEST(FileParser, malformedFileIsAnError) {
	auto const file = TempFile{"name: kvic\nnot a record\n"};
	EXPECT_TRUE(parseConfigFile(Solace::StringView{file.path}).isError());
}

TEST(FileParser, customSyntax) {
	auto const file = TempFile{"# comment\nname = kvic\n"};

	auto maybeConfig = parseConfigFile(Solace::StringView{file.path}, Syntax{"=", "\n", "#"});
	ASSERT_TRUE(maybeConfig.isOk());
	EXPECT_EQ((*maybeConfig).get("name"), Solace::StringView{"kvic"});
}

TEST(FileParser, configFileIsIterable) {
	auto const file = TempFile{ConfigText};

	auto maybeConfig = parseConfigFile(Solace::StringView{file.path});
	ASSERT_TRUE(maybeConfig.isOk());

	auto count = 0;
	for (auto const& entry : *maybeConfig) {
		EXPECT_FALSE(entry.key.empty());
		++count;
	}
	EXPECT_EQ(2, count);
	EXPECT_EQ(3U, (*maybeConfig).getAs<Solace::uint32>("count").unwrap());
}

TEST(FileParser, directoryIsAnError) {
	EXPECT_TRUE(parseConfigFile(Solace::StringView{"/tmp"}).isError());
}

TEST(FileParser, missingFileIsAnError) {
	EXPECT_TRUE(parseConfigFile(Solace::StringView{"/nonexistent/kvic.cfg"}).isError());
}

TEST(FileParser, tooLongFileNameIsAnError) {
	auto const name = std::string(8000, 'a');
	EXPECT_TRUE(parseConfigFile(Solace::StringView{name.data(), static_cast<Solace::StringView::size_type>(name.size())})
				.isError());
}
