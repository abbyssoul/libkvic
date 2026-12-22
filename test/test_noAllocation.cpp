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
 *	@file test/test_noAllocation.cpp
 *	@brief		Parsing, lookups and reading config files allocate no memory
 ******************************************************************************/
#include <kvic/kvic.hpp>  // Class being tested

#include <solace/mutableMemoryView.hpp>

#include <gtest/gtest.h>

#include <cstdio>  // std::remove
#include <cstdlib>  // malloc, free
#include <cstring>  // strlen
#include <new>

#if KVIC_HAS_POSIX
#include <unistd.h>
#endif


using namespace kvic;


// Count every allocation in the test binary, so that a test can check that a block of code made none.
namespace {

std::size_t allocationCount = 0;

void* countedAllocate(std::size_t size) noexcept {
	allocationCount += 1;

	return std::malloc(size ? size : 1);
}

}  // anonymous namespace

// Replace every non-aligned form, so that memory is always freed by the matching function.
void* operator new(std::size_t size) {
	if (void* p = countedAllocate(size)) {
		return p;
	}

	throw std::bad_alloc{};
}
void* operator new[](std::size_t size) { return operator new(size); }
void* operator new(std::size_t size, std::nothrow_t const&) noexcept { return countedAllocate(size); }
void* operator new[](std::size_t size, std::nothrow_t const&) noexcept { return countedAllocate(size); }

void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::nothrow_t const&) noexcept { std::free(p); }
void operator delete[](void* p, std::nothrow_t const&) noexcept { std::free(p); }


namespace {

constexpr char ConfigText[] = "; settings\nname: kvic\nthreads: 4 ; per core\nratio: 0.25\nname: again\n";

}  // anonymous namespace


TEST(NoAllocation, parsingAndLookupsDoNotAllocate) {
	auto const before = allocationCount;
	{
		auto const maybeConfig = parseConfig(ConfigText);
		ASSERT_TRUE(maybeConfig.isOk());
		auto const config = *maybeConfig;

		EXPECT_EQ(config.get("name"), Solace::StringView{"again"});
		EXPECT_EQ(4U, config.getAs<Solace::uint32>("threads").unwrap());
		EXPECT_DOUBLE_EQ(0.25, config.getAs<Solace::float64>("ratio").unwrap());
		EXPECT_TRUE(config.getAs<Solace::uint32>("missing").isError());
		EXPECT_TRUE(config.getAs<Solace::uint32>("name").isError());
		EXPECT_EQ(4U, config.size());

		EXPECT_TRUE(parseConfig("not a record").isError());
	}
	EXPECT_EQ(before, allocationCount);
}

TEST(NoAllocation, indexAndStrictValidationDoNotAllocate) {
	Entry	   slots[4];
	auto const before = allocationCount;
	auto const parsed = parseConfig(ConfigText);
	ASSERT_TRUE(parsed.isOk());
	auto const index = (*parsed).index(slots);
	ASSERT_TRUE(index.isOk());
	EXPECT_EQ(Solace::StringView{"again"}, (*index).get("name"));
	auto const strict = parseConfigDetailed(ConfigText, Syntax{":", "\n", ";", Validation::Strict});
	EXPECT_TRUE(strict.isError());
	EXPECT_EQ(before, allocationCount);
}


#if KVIC_HAS_POSIX
TEST(NoAllocation, readingFilesDoesNotAllocate) {
	char path[] = "/tmp/kvic_noalloc_XXXXXX";
	auto const fd = mkstemp(path);
	ASSERT_NE(-1, fd);
	auto const size = strlen(ConfigText);
	ASSERT_EQ(static_cast<ssize_t>(size), write(fd, ConfigText, size));
	close(fd);

	int fds[2];
	ASSERT_EQ(0, pipe(fds));
	ASSERT_EQ(static_cast<ssize_t>(size), write(fds[1], ConfigText, size));
	close(fds[1]);
	char buffer[256];

	auto const before = allocationCount;
	{
		auto const mapped = parseConfigFile(Solace::StringView{path});
		ASSERT_TRUE(mapped.isOk());
		EXPECT_EQ((*mapped).get("threads"), Solace::StringView{"4"});

		auto const streamed = readConfig(fds[0], Solace::wrapMemory(buffer));
		ASSERT_TRUE(streamed.isOk());
		EXPECT_EQ((*streamed).get("threads"), Solace::StringView{"4"});
	}
	EXPECT_EQ(before, allocationCount);

	close(fds[0]);
	std::remove(path);
}
#endif  // KVIC_HAS_POSIX
