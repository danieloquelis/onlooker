# Onlooker for AI coding agents

A skill that tells an AI agent how to add Onlooker to a Meta Quest Unity
app: check the project, add the package, build, film, and check it runs.
Nothing to clone.

**Claude Code:**

```
/plugin install onlooker --marketplace danieloquelis/onlooker
```

Then ask, in your Unity project, to add Onlooker, or run
`/onlooker:add-to-unity`.

**Other agents** that read the Agent Skills format
([agentskills.io](https://agentskills.io)): copy
[`skills/add-to-unity/`](skills/add-to-unity/) into the agent's skills
folder, or point the agent at the raw file:
`https://raw.githubusercontent.com/danieloquelis/onlooker/main/ai/onlooker/skills/add-to-unity/SKILL.md`.
