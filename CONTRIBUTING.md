# Contributing

## Commit messages

Onlooker follows the European Commission's
[Git commit guidelines](https://ec.europa.eu/component-library/v1.15.0/eu/docs/conventions/git/)
(the AngularJS convention), with the house rules below.

### Format

```
<type>(<scope>): <subject>

<body>

<footer>
```

The header is required. Scope, body and footer are optional.

### Types

| Type | Use for |
|---|---|
| `feat` | A new feature |
| `fix` | A bug fix |
| `docs` | Documentation only |
| `style` | Formatting that does not change meaning |
| `refactor` | A change that neither fixes a bug nor adds a feature |
| `perf` | A change that improves performance |
| `test` | Adding or correcting tests |
| `chore` | Build process, tooling, repository housekeeping |

### Scopes

The scope says which part of the monorepo changed.

| Scope | Path |
|---|---|
| `core` | `core/` |
| `unity` | `plugins/unity/` |
| `ios` | `apps/ios/` |
| `spike` | `spikes/` |
| `docs` | `docs/` |
| `repo` | Root files and repository setup |

New plugins and apps take their folder name as scope (`unreal`, `android`,
`desktop`).

### Subject

- Imperative, present tense: "add", not "added" or "adds".
- No capital first letter.
- No full stop at the end.

### Body and footer

- Body: only when the header cannot carry it. Say why the change was made and
  how it differs from before, in the imperative.
- Footer: breaking changes start with `BREAKING CHANGE:`. Issues are referenced
  as `Closes #123`.
- Reverts start with `revert:` followed by the header of the reverted commit;
  the body says `This reverts commit <hash>.`

### House rules

- **Short and focused.** One logical change per commit. Aim for a header under
  72 characters; no line may exceed 100. Most commits need no body.
- **No AI attribution.** No `Co-Authored-By` lines for AI assistants and no
  "generated with" footers, in commits or pull requests.

### Examples

```
feat(unity): render extra camera with transparent background
fix(ios): pair frames by capture timestamp
docs(spike): record QR alignment findings
chore(repo): add commit message hook
```

### Enforcement

A commit hook checks the format. Enable it once per clone:

```
git config core.hooksPath .githooks
```

## License

Contributions are accepted under the [MIT License](LICENSE).
