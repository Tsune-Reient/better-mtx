# Contributing to Better MTX

Thanks for wanting to help! Bug reports, fixes and new features are all welcome. This page covers what a pull request needs before it can be merged.

## Sign your commits

**Every commit has to be signed and show as Verified on GitHub.** The repository enforces this, and it's the one rule we can't make exceptions for. This mod patches a running game, so players need to be able to trust where every change came from.

If you already use an SSH key with GitHub, this is all it takes (with Git 2.34 or newer):

```
git config gpg.format ssh
git config user.signingkey ~/.ssh/id_ed25519.pub
git config commit.gpgsign true
```

Then add the same key on GitHub under **Settings → SSH and GPG keys → New SSH key**, with **Signing Key** as the key type. A key you only added for logging in doesn't count, so it has to be added a second time for signing. The email on your commits also has to be a verified one on your GitHub account.

GitHub's guide covers GPG and the other options: [Managing commit signature verification](https://docs.github.com/en/authentication/managing-commit-signature-verification).

**Already have unsigned commits in your branch?** Sign them again and update your pull request (use your own remote's name if it isn't `origin`):

```
git fetch https://github.com/steb-git/better-mtx experimental
git rebase --force-rebase --gpg-sign FETCH_HEAD
git push --force-with-lease origin your-branch
```

This rewrites the commits, so only do it on your own branch. You can only sign for yourself, so if someone else also has commits in it, talk to them first.

## Opening a pull request

1. Start from the latest `experimental` branch, and open your pull request against it. `main` only gets changes that have been tested there.
2. For anything big, open an issue first, so you don't spend time on something that doesn't fit.
3. Keep each pull request to one topic, with one commit per separate change.
4. Say what it changes, how you tested it, and what you haven't tested yet.
5. If there's a conflict, rebase on `experimental`.

Your code gets read in full and tested in the game before it's merged. You'll be credited for your work, and it will be covered by the project's [MIT License](LICENSE).

## What the code has to follow

- **No game files.** Nothing from the PC or console versions can be in the repository: no executables, scripts, textures, music or videos, converted ones included.
- **No ready-made binaries.** Send the source, and we'll build it ourselves.
- **Keep it in one ASI.** New features should be built into `BetterMTX.asi` with the normal Visual Studio build, so players only have one file to install and update.
- **Settings go in `BetterMTX.ini`,** not in the registry.
- **Check before you patch.** Compare the original bytes first. If they don't match, leave that spot alone and say so in `BetterMTX.log`.
- **Don't change how the game rides by default.** Anything that affects physics or timing needs an option, with the original behaviour as the default.
- **Mind slower PCs.** The default settings should hold 60 fps on integrated graphics. Heavier effects need their own option.
- **Nothing hidden.** No obfuscated code, and nothing meant to get around an antivirus. If something gets flagged, we report it as a false positive.

## Building and testing

The README covers [building](README.md#building-it), [testing](README.md#testing-it) and [how the patches stay safe](README.md#how-the-patches-stay-safe). Tests should run on Windows, since that's what the mod is made for.

Please test in the actual game too, and mention your Windows version and graphics card.

## Reporting a problem

See [Reporting a problem](README.md#reporting-a-problem) in the README for what to include.
