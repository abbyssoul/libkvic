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

#include <solace/output_utils.hpp>

#include <cstdlib>
#include <getopt.h>
#include <iostream>


int
main(int argc, char* argv[]) {
	auto name = Solace::StringView{"config.cfg"};
	for (;;) {
		auto const option = getopt(argc, argv, "f:h");
		if (option == -1) {
			break;
		}
		if (option == 'h') {
			std::cout << "Usage: " << argv[0] << " [-f FILE] [KEY]...\nDefault file: config.cfg\n";
			return EXIT_SUCCESS;
		}
		if (option != 'f') {
			return EXIT_FAILURE;
		}
		auto const path = Solace::makeStringView(optarg);
		if (!path) {
			std::cerr << "File name is too long\n";
			return EXIT_FAILURE;
		}
		name = *path;
	}

	auto const file = kvic::parseConfigFileDetailed(name);
	if (!file) {
		auto const& error = file.getError();
		std::cerr << name;
		if (error.position) {
			std::cerr << " at record " << (*error.position).recordIndex + 1 << ", byte "
					  << (*error.position).byteOffset;
		}
		std::cerr << ": " << error.cause << '\n';
		return EXIT_FAILURE;
	}

	if (optind == argc) {
		for (auto const entry : *file) {
			std::cout << entry.key << ": " << entry.value << '\n';
		}
	}

	auto status = EXIT_SUCCESS;
	for (auto i = optind; i < argc; ++i) {
		auto const key = Solace::makeStringView(argv[i]);
		if (!key) {
			std::cerr << "Key is too long\n";
			return EXIT_FAILURE;
		}
		if (auto const value = (*file).get(*key)) {
			std::cout << *key << ": " << *value << '\n';
		} else {
			std::cerr << name << ": no key " << *key << '\n';
			status = EXIT_FAILURE;
		}
	}

	return status;
}
