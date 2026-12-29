# Workflows waiting to be installed

These are the new versions of `.github/workflows/FullCompileCheck.yml` and
`.github/workflows/ReleaseBuilds.yml`. They were written by an automated
assistant whose GitHub access isn't allowed to change files under
`.github/workflows/` (GitHub requires the `workflow` permission for that), so
they are parked here for review.

To install them, a maintainer moves them into place with one commit:

```bash
git mv -f .github/pending-workflows/FullCompileCheck.yml .github/workflows/FullCompileCheck.yml
git mv -f .github/pending-workflows/ReleaseBuilds.yml .github/workflows/ReleaseBuilds.yml
git rm -q .github/pending-workflows/README.md
git commit -m "Install CI and release workflows"
```

Until then, pushing a version tag starts no release and pull requests get no CI.
The `release_workflow` and `version_metadata` tests check the staged copy of
`ReleaseBuilds.yml` while it is here, and the installed one afterwards.
