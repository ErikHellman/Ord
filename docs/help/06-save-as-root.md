section: Basics
words: sudo root administrator permission denied etc password protected sudoedit
run: open-remote

# Save as root

Some files belong to the system, such as those in `/etc`. Ord itself never runs as root. On this computer, let `sudoedit` open the file:

```sh
SUDO_EDITOR="ord --wait" sudoedit /etc/hosts
```

Edit the text, save it and close the tab. `sudoedit` then asks nothing more and puts the file in its place.

For a file on another computer ({open-remote}), Ord asks "Save with sudo?" when you have no permission to change it.
