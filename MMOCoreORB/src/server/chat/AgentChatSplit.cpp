/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

// AgentChat::split on its own: it uses only the standard library, so it can be
// tested without the server.

#include "AgentChat.h"

std::vector<std::u16string> AgentChat::split(const std::u16string& text, size_t partChars) {
	std::vector<std::u16string> parts;
	std::u16string current;

	const auto isSpace = [](char16_t c) { return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n'; };

	const auto trim = [&isSpace](const std::u16string& s) {
		size_t begin = 0, end = s.size();

		while (begin < end && isSpace(s[begin]))
			begin++;

		while (end > begin && isSpace(s[end - 1]))
			end--;

		return s.substr(begin, end - begin);
	};

	const auto flush = [&]() {
		if (!current.empty())
			parts.push_back(current);

		current.clear();
	};

	// Tells are one line each: short lines are packed into one tell, separated by
	// a space, and a long line is cut at the last space that fits.
	size_t start = 0;

	while (start <= text.size()) {
		size_t newline = text.find(u'\n', start);
		size_t stop = newline == std::u16string::npos ? text.size() : newline;
		std::u16string line = trim(text.substr(start, stop - start));

		start = stop + 1;

		while (!line.empty()) {
			size_t room = current.empty() ? partChars : (current.size() + 1 < partChars ? partChars - current.size() - 1 : 0);

			if (line.size() <= room) {
				if (!current.empty())
					current += u' ';

				current += line;
				break;
			}

			if (!current.empty()) {
				// Start the line on a fresh tell rather than cut it to fill this one.
				flush();
				continue;
			}

			size_t cut = partChars;

			while (cut > 0 && !isSpace(line[cut]))
				cut--;

			if (cut == 0) {
				cut = partChars;

				// Never cut between the two halves of a surrogate pair.
				if (line[cut] >= 0xDC00 && line[cut] <= 0xDFFF)
					cut--;
			}

			current = trim(line.substr(0, cut));
			flush();
			line = trim(line.substr(cut));
		}

		if (newline == std::u16string::npos)
			break;
	}

	flush();

	return parts;
}
