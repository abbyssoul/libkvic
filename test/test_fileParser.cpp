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

#include <cerrno>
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

}  // anonymous namespace


TEST(FileParser, readsPipeIntoCallerBuffer) {
	auto const pipe = FilledPipe{"key0: value0\nkey999: value999\n"};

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
	auto const pipe = FilledPipe{"key: value"};

	char buffer[3];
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


TEST(FileParser, rejectsEmptyAndEmbeddedNulNames) {
	auto const file = TempFile{ConfigText};
	auto const path = Solace::StringView{file.path, strlen(file.path) + 2};
	EXPECT_TRUE(parseConfigFile(path).isError());
	EXPECT_TRUE(parseConfigFile(Solace::StringView{}).isError());
}


TEST(FileParser, movesTransferTheMappingAndClearTheSource) {
	auto const first  = TempFile{"one: 1"};
	auto const second = TempFile{"two: 2"};
	auto	   src	  = parseConfigFile(first.path);
	auto	   dst	  = parseConfigFile(second.path);
	ASSERT_TRUE(src.isOk());
	ASSERT_TRUE(dst.isOk());
	auto moved = Solace::mv(*src);
	EXPECT_TRUE((*src).config().text().empty());
	EXPECT_EQ(Solace::StringView{"1"}, moved.get("one"));
	*dst = Solace::mv(moved);
	EXPECT_TRUE(moved.config().text().empty());
	EXPECT_EQ(Solace::StringView{"1"}, (*dst).get("one"));
	EXPECT_FALSE((*dst).has("two"));
}


TEST(FileParser, overflowConsumesOnlyOneProbeByte) {
	auto const pipe = FilledPipe{"a: 1\nXY"};
	char	   buffer[5];
	auto const result = readConfigDetailed(pipe.fds[0], Solace::wrapMemory(buffer));
	ASSERT_TRUE(result.isError());
	EXPECT_EQ(static_cast<int>(ConfigError::BufferTooSmall), result.getError().cause.value());
	EXPECT_TRUE(result.getError().position.isNone());
	char remaining = 0;
	ASSERT_EQ(1, read(pipe.fds[0], &remaining, 1));
	EXPECT_EQ('Y', remaining);
}


TEST(FileParser, rejectsOversizeFileBeforeMappingAndLimitsStreamViews) {
	auto content	  = std::string(Solace::StringView::MaxSize, 'a');
	content[1]		  = ':';
	auto const exact  = TempFile{content.c_str()};
	auto const mapped = parseConfigFile(exact.path);
	ASSERT_TRUE(mapped.isOk());
	EXPECT_EQ(Solace::StringView::MaxSize, (*mapped).config().text().size());

	content += 'x';
	auto const large   = TempFile{content.c_str()};
	auto const failure = parseConfigFile(large.path);
	ASSERT_TRUE(failure.isError());
	EXPECT_EQ(EFBIG, failure.getError().value());
	auto const fd = open(large.path, O_RDONLY);
	ASSERT_NE(-1, fd);
	static char buffer[Solace::StringView::MaxSize + 1];
	auto const	stream = readConfig(fd, Solace::wrapMemory(buffer));
	close(fd);
	ASSERT_TRUE(stream.isError());
	EXPECT_EQ(static_cast<int>(ConfigError::BufferTooSmall), stream.getError().value());
}


TEST(FileParser, strictFileAndStreamErrorsHaveRecordPositions) {
	auto const syntax = Syntax{":", "\n", ";", Validation::Strict};
	auto const file	  = TempFile{"a:1\na:2"};
	auto const mapped = parseConfigFileDetailed(file.path, syntax);
	ASSERT_TRUE(mapped.isError());
	ASSERT_TRUE(mapped.getError().position.isSome());
	EXPECT_EQ(1U, (*mapped.getError().position).recordIndex);
	EXPECT_EQ(4U, (*mapped.getError().position).byteOffset);
	auto const pipe = FilledPipe{"a:1\na:2"};
	char	   buffer[16];
	auto const stream = readConfigDetailed(pipe.fds[0], Solace::wrapMemory(buffer), syntax);
	ASSERT_TRUE(stream.isError());
	EXPECT_EQ(mapped.getError().cause, stream.getError().cause);
	EXPECT_EQ(4U, (*stream.getError().position).byteOffset);
}


TEST(FileParser, replacementByRenamePreservesTheOriginalMapping) {
	auto const oldFile	  = TempFile{"key: old"};
	auto const newFile	  = TempFile{"key: new"};
	auto const oldMapping = parseConfigFile(oldFile.path);
	ASSERT_TRUE(oldMapping.isOk());
	ASSERT_EQ(0, std::rename(newFile.path, oldFile.path));
	auto const newMapping = parseConfigFile(oldFile.path);
	ASSERT_TRUE(newMapping.isOk());
	EXPECT_EQ(Solace::StringView{"old"}, (*oldMapping).get("key"));
	EXPECT_EQ(Solace::StringView{"new"}, (*newMapping).get("key"));
}


TEST(FileParser, readsManyRecordsFromADescriptorWithoutPipeCapacityAssumptions) {
	auto content = std::string{};
	for (int i = 0; i < 1000; ++i) {
		content += "key" + std::to_string(i) + ": value" + std::to_string(i) + "\n";
	}
	auto const file = TempFile{content.c_str()};
	auto const fd	= open(file.path, O_RDONLY);
	ASSERT_NE(-1, fd);
	static char buffer[32 * 1024];
	auto const	parsed = readConfig(fd, Solace::wrapMemory(buffer));
	close(fd);
	ASSERT_TRUE(parsed.isOk());
	EXPECT_EQ(1000U, (*parsed).size());
	EXPECT_EQ(Solace::StringView{"value999"}, (*parsed).get("key999"));
}


TEST(FileParser, oversizedNativePathIsAnError) {
	auto const path = std::string(Solace::StringView::MaxSize + 1, 'x');
	EXPECT_TRUE(parseConfigFile(path.c_str()).isError());
}


TEST(FileParser, configFileForwardsSizeEmptyAndIndex) {
	auto const emptyFile = TempFile{""};
	auto const emptyCfg	 = parseConfigFile(emptyFile.path);
	ASSERT_TRUE(emptyCfg.isOk());
	EXPECT_TRUE((*emptyCfg).empty());
	EXPECT_EQ(0U, (*emptyCfg).size());

	auto const file	  = TempFile{"threads: 8\nname: demo\n"};
	auto const mapped = parseConfigFile(file.path);
	ASSERT_TRUE(mapped.isOk());
	EXPECT_FALSE((*mapped).empty());
	EXPECT_EQ(2U, (*mapped).size());

	Entry	   slots[4]{};
	auto const index = (*mapped).index(slots);
	ASSERT_TRUE(index.isOk());
	EXPECT_EQ(8U, (*index).getAs<Solace::uint32>("threads").unwrap());
}
