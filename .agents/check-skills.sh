#!/bin/sh
# Checks that the skills for agents who work on this repository agree with each other:
# every .agents/skills/<name>/SKILL.md has a pointer .claude/skills/<name>/SKILL.md with the
# same front matter (name and description) that names the real file, there is no pointer to
# nothing, the name equals the folder, and AGENTS.md lists the skill.
# Run from anywhere: sh .agents/check-skills.sh
cd "$(dirname "$0")/.." || exit 1

fail=0
problem() { echo "FAIL: $*"; fail=1; }

# The front matter of a file: the lines between the first two "---" lines, CR removed.
front() { tr -d '\r' < "$1" | awk 'NR == 1 && $0 != "---" { exit } NR > 1 && $0 == "---" { exit } NR > 1 { print }'; }

for dir in .agents/skills/*/; do
	name=$(basename "$dir")
	# Shared skills copied in by `npx skills add` are not ours: no pointer, not in the table.
	case "$name" in core3-*|swg-source-*) continue ;; esac
	real=".agents/skills/$name/SKILL.md"
	pointer=".claude/skills/$name/SKILL.md"
	[ -f "$real" ] || { problem "$real is missing"; continue; }
	front "$real" | grep -qx "name: $name" || problem "$real: name is not $name"
	front "$real" | grep -q '^description: .*Use ' || problem "$real: the description does not say when to use it"
	if [ ! -f "$pointer" ]; then
		problem "$pointer is missing"
		continue
	fi
	[ "$(front "$real")" = "$(front "$pointer")" ] || problem "$pointer: front matter differs from $real"
	grep -q "$real" "$pointer" || problem "$pointer does not name $real"
	grep -q "($real)" AGENTS.md || problem "AGENTS.md does not list $real"
done

for dir in .claude/skills/*/; do
	name=$(basename "$dir")
	case "$name" in core3-*|swg-source-*) continue ;; esac
	[ -d ".agents/skills/$name" ] || problem ".claude/skills/$name points to nothing"
done

[ "$fail" = 0 ] && echo "ok skills: pointers and AGENTS.md agree"
exit "$fail"
