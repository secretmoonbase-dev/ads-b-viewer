#pragma once

#include <iostream>
#include <string>

namespace check {

	// The harness every test binary shares: report each check, print one line,
	// exit with the failure count. One main per binary, so one counter per binary.
	// Test files pull it in with `using check::report;` and keep calling report().
	inline int failures = 0;

	inline void report(bool ok, const char* what) {
		if (!ok) {
			++failures;
			std::cerr << "FAIL: " << what << '\n';
		}
	}

	inline int summary(const char* suite) {
		if (failures) {
			std::cout << suite << ": " << std::to_string(failures) << " checks failed\n";
			return 1;
		}
		std::cout << suite << ": all checks passed\n";
		return 0;
	}

}
