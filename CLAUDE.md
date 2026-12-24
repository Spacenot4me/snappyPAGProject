@AGENTS.md

## Claude-specific instructions

- At the start of a session, read `Progress.md` first, then the current task in
  `plan.md` and the requirements it names in `specs.md`.
- Use a subagent for the independent review in `AGENTS.md`. Start it with a fresh
  context, never as a copy of the current conversation.
- Ask the owner before anything that needs approval, and continue with work that
  does not depend on the answer.
