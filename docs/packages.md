# The repositories for apt, dnf and pacman

Users add the repository one time. Then their package manager installs Ord and brings each new
version. This is for x86-64, and for the distributions that `tools/package` builds for.

The commands below work after the first release is published with the key in place. `FINGERPRINT` is
that of `packaging/repository/ord.asc`:
`gpg --show-keys packaging/repository/ord.asc` shows it.

## For users

Ubuntu 26.04:

```sh
sudo apt install curl
curl -fsSL https://erikhellman.github.io/Ord/packages/ord.sources | sudo tee /etc/apt/sources.list.d/ord.sources
sudo apt update
sudo apt install ord
```

Fedora 45. The first install shows the fingerprint of the key and asks for a yes:

```sh
curl -fsSL https://erikhellman.github.io/Ord/packages/ord.repo | sudo tee /etc/yum.repos.d/ord.repo
sudo dnf install ord
```

Arch:

```sh
curl -fsSLO https://erikhellman.github.io/Ord/packages/ord.asc
sudo pacman-key --add ord.asc
sudo pacman-key --lsign-key FINGERPRINT
printf '\n[ord]\nSigLevel = Required\nServer = https://erikhellman.github.io/Ord/packages/arch/$arch\n' | sudo tee -a /etc/pacman.conf
sudo pacman -Syu ord
```

## For the project

- **Set up, one time:** the owner runs `tools/make-package-key <file>`. It makes the key, stores the
  secret part on GitHub for `main` only, and turns on GitHub Pages. Keep the copy of the key in a
  password manager, delete the file, and commit the public key.
- **Each release:** publish the draft of `release.yml`. `pages.yml` then makes the repositories again
  from the three newest releases, signs them, and replaces the site. Nothing else is necessary.
- **Take a release back:** delete it, or make it a draft again. Computers that have it keep it until a
  newer version comes.
- **Test:** `tools/test-repository` installs and updates stand-ins in containers of the three
  distributions, and checks that changed packages and lists are refused. Pull requests run it.

`tools/repository` has the details of the files. The package for Ubuntu contains Qt and FFmpeg under
the LGPL. Their source is at the release on GitHub that the package comes from, so do not delete the
source of a release that the site still has.

## Limits

- A new version of Qt in Fedora or Arch can need a new build of Ord, because Ord uses private parts of
  Qt. Fedora then holds the update of Qt back until Ord has one. On Arch, Ord can fail to start.
- GitHub Pages permits 1 GB for a site and about 100 GB of downloads each month.
- A move to another address must keep the old one working, because it is in the settings of users.
