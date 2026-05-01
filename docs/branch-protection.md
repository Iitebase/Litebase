# Branch protection setup

Use GitHub rulesets to protect main and master.

## Recommended settings

- Require pull requests before merging.
- Require status checks to pass: CI.
- Require at least 1 approval.
- Restrict force pushes and deletions.
- Allow bypass for organization owners.

## GitHub UI steps

1. Go to Settings -> Rules -> Rulesets.
2. Create a new ruleset for branches.
3. Target branches: main and master.
4. Enable the required settings listed above.
5. Add organization owners to the bypass list.
