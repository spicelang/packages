# targz

Pack directories into `.tar.gz` archives and extract them, written in Spice. It combines the
[`gzip`](../gzip) and [`tar`](../tar) packages and needs no `zlib` or `libarchive`.

## Installation

```toml
[dependencies]
targz = "^0.1.0"
```

```spice
import "spice_packages/targz/targz";
```

Spice Shaker installs `gzip` and `tar` as dependencies. For in-memory archives or single entries, use those two packages
directly.

## Quick start

```spice
import "spice_packages/targz/targz";

f<int> main() {
    String error;

    // Pack ./project into project.tar.gz
    if !targzPack("project", "project.tar.gz", error) {
        printf("Packing failed: %s\n", error.getRaw());
        return 1;
    }

    // Extract it, with a limit of 100 MiB for the unpacked data
    if !targzExtract("project.tar.gz", "restored", error, 104857600l) {
        printf("Extracting failed: %s\n", error.getRaw());
        return 1;
    }
    return 0;
}
```

## API

| Function                                                                | Description                                  |
|-------------------------------------------------------------------------|----------------------------------------------|
| `targzPack(string sourceDir, string archivePath, String& error) -> bool` | Packs a directory with all its contents     |
| `targzExtract(string archivePath, string destDir, String& error, unsigned long maxSize = 0l) -> bool` | Extracts a tar.gz (or plain tar) archive |

## Behavior

- Entries are stored relative to the packed directory. Files get the mode `0644`, or `0755` if executable, and no owner
  or modification time, so packing the same input twice gives the same archive.
- Extraction first checks all paths: an absolute path or a `..` component fails the whole extraction before anything is
  written. Symbolic links, hard links and devices in the archive are skipped. Existing files are overwritten.
- Set `maxSize` when extracting untrusted archives, to limit the unpacked size.
- Symbolic links in the packed directory are followed for files and stored as empty directories for directories.
