# Rules for Claude sessions in this repository

These two skills are mandatory in every session and for every subagent:

- **ponytail** (plugin): invoke `ponytail:ponytail` before any code or config change. Smallest change that fully solves the task.
- **reverse-engineering** (`.claude/skills/reverse-engineering/SKILL.md`): invoke it, or read that file when it is not in the skill list, before analysing the game's binary, the recompiled code, IPC traces, or the runtime's service behaviour. Cite `file:line` or an address for every claim and tag it *read in source*, *observed at runtime* or *inferred*.

When delegating to subagents, tell each one to read both before starting.
