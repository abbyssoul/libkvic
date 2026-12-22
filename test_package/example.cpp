/*
*  Copyright 2021 Ivan Ryabov
*
*  Licensed under the Apache License, Version 2.0 (the "License");
*  you may not use this file except in compliance with the License.
*  You may obtain a copy of the License at
*
*      http://www.apache.org/licenses/LICENSE-2.0
*
*  Unless required by applicable law or agreed to in writing, software
*  distributed under the License is distributed on an "AS IS" BASIS,
*  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
*  See the License for the specific language governing permissions and
*  limitations under the License.
*/
#include <kvic/kvic.hpp>

#include <cstdlib>  // EXIT_SUCCESS/EXIT_FAILURE


int main() {
	auto maybeConfig = kvic::parseConfig("name: libkvic\n; a comment\nversion: 1");
	if (!maybeConfig) {
		return EXIT_FAILURE;
	}

	auto const config = *maybeConfig;
	kvic::Entry slots[2];
	auto const	index = config.index(slots);
	if (!index) {
		return EXIT_FAILURE;
	}
	auto const name	   = (*index).get("name");
	auto const version = config.getAs<Solace::uint32>("version");

	return (name.isSome() && *name == Solace::StringView{"libkvic"} && version.isOk() && *version == 1)
			? EXIT_SUCCESS
			: EXIT_FAILURE;
}
