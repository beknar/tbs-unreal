"""Copy the asset packs named in packs.json into Content/, with everything they reference.

The source projects are only ever read. Every copied file is hashed as it is read and
hashed again from the copy. A file already present and unchanged is left alone; one that
differs is reported and kept unless --overwrite is given, because it may have been
edited in this project.

    python pipeline/copy_packs.py [--dry-run] [--overwrite] [--new] [--source <part of a source path>]

--new skips files that an earlier run already copied and verified, going by size and time. Leave
it out to hash everything again.

A root in packs.json is a folder, a package, or a pattern such as Pack/Buildings/*Tower*.
"""
import argparse
import hashlib
import json
import re
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
target = repo / "Content"
manifest_path = repo / "pipeline" / "packs_manifest.json"

# Package paths are stored uncompressed in the header at the start of each package.
HEADER = 4 << 20
ASCII = re.compile(rb"/Game/[A-Za-z0-9_\-./ &()+,'!\[\]]+")
WIDE = re.compile(rb"/\x00G\x00a\x00m\x00e\x00/\x00(?:[^\x00]\x00)+")
PACKAGES = {".uasset", ".umap"}


def references(path):
    with open(path, "rb") as f:
        data = f.read(HEADER)
    names = {m.group().decode("ascii") for m in ASCII.finditer(data)}
    names |= {m.group().decode("utf-16-le", "ignore") for m in WIDE.finditer(data)}
    return {n.split(".")[0].rstrip("/ ")[len("/Game/"):] for n in names}


def package(content, name):
    for ext in PACKAGES:
        path = content / (name + ext)
        if name and path.is_file():
            return path
    return None


def numbered(content, name, listings):
    """Packages called name_<digits>.

    Unreal stores a trailing number apart from the rest of the name, so a reference to
    M_Shoes_1 reads as M_Shoes in the header. Every numbered sibling is taken, because
    the scan cannot tell which one was meant.
    """
    folder, _, stem = name.rpartition("/")
    if folder not in listings:
        by_stem = {}
        path = content / folder
        for p in path.iterdir() if path.is_dir() else ():
            m = re.fullmatch(r"(.+)_(\d+)", p.stem)
            if m and p.suffix in PACKAGES:
                by_stem.setdefault(m.group(1), []).append(p)
        listings[folder] = by_stem
    return listings[folder].get(stem, [])


def closure(content, roots, pool):
    found, listings = set(), {}

    def add(paths):
        new = [p for p in paths if p not in found]
        found.update(new)
        # A map saved with one file per actor keeps those actors in parallel folders.
        for p in list(new):
            if p.suffix == ".umap":
                rel = p.relative_to(content).with_suffix("")
                for side in ("__ExternalActors__", "__ExternalObjects__"):
                    folder = content / side / rel
                    if folder.is_dir():
                        extra = [q for q in folder.rglob("*") if q.is_file() and q not in found]
                        found.update(extra)
                        new += extra
        return new

    start = []
    for root in roots:
        single = package(content, root)
        folder = content / root
        if single:
            start.append(single)
        elif folder.is_dir():
            start += [p for p in folder.rglob("*") if p.is_file()]
        elif "*" in root and (matches := [p for p in content.glob(root) if p.suffix in PACKAGES]):
            start += matches
        else:
            sys.exit(f"missing pack: {folder}")
    todo = add(start)
    while todo:
        scans = pool.map(references, [p for p in todo if p.suffix in PACKAGES])
        names = set().union(*scans)
        hits = [p for p in (package(content, n) for n in names) if p]
        for n in names:
            hits += numbered(content, n, listings)
        todo = add(hits)
    return found


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(8 << 20):
            h.update(block)
    return h.hexdigest()


def copy(job):
    source, dest, overwrite = job
    if dest.exists():
        old, new = digest(dest), digest(source)
        if old == new:
            return "same", new
        if not overwrite:
            return "differs", old
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_name(dest.name + ".part")
    h = hashlib.sha256()
    with open(source, "rb") as a, open(part, "wb") as b:
        while block := a.read(8 << 20):
            h.update(block)
            b.write(block)
    if digest(part) != h.hexdigest():
        part.unlink()
        raise OSError(f"copy does not match its source: {source}")
    shutil.copystat(source, part)
    part.replace(dest)
    return "copied", h.hexdigest()


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--dry-run", action="store_true")
    args.add_argument("--overwrite", action="store_true")
    args.add_argument("--new", action="store_true", help="skip files already copied, going by size and time")
    args.add_argument("--source", default="", help="only sources whose path contains this")
    args = args.parse_args()
    plan = {}
    with ThreadPoolExecutor(8) as pool:
        for spec in json.loads((repo / "pipeline/packs.json").read_text())["sources"]:
            content = Path(spec["content"])
            if args.source not in spec["content"]:
                continue
            files = closure(content, spec["roots"], pool)
            size = sum(p.stat().st_size for p in files)
            print(f"{content}: {len(files)} files, {size / 2**30:.2f} GB", flush=True)
            for p in files:
                rel = p.relative_to(content)
                if rel in plan:
                    sys.exit(f"two sources provide {rel}")
                plan[rel] = p
        total = sum(p.stat().st_size for p in plan.values())
        if not plan:
            sys.exit(f"no source matches {args.source}")
        free = shutil.disk_usage(repo).free
        print(f"total {len(plan)} files, {total / 2**30:.2f} GB; {free / 2**30:.0f} GB free", flush=True)
        if args.dry_run:
            return
        if free < total * 3:
            sys.exit("not enough free space for the packs, their derived data and a package")
        # A partial run adds to the record; a full run replaces it.
        manifest = json.loads(manifest_path.read_text()) if args.source or args.new else {}

        def unchanged(rel):
            old, new = plan[rel].stat(), target / rel
            known = manifest.get(rel.as_posix())
            return bool(known) and new.is_file() and known["bytes"] == old.st_size == new.stat().st_size \
                and abs(new.stat().st_mtime - old.st_mtime) < 2

        order = sorted(r for r in plan if not (args.new and unchanged(r)))
        print(f"{len(plan) - len(order)} already copied, {len(order)} to do", flush=True)
        jobs = [(plan[r], target / r, args.overwrite) for r in order]
        counts, done = {}, 0
        for rel, (state, sha) in zip(order, pool.map(copy, jobs)):
            counts[state] = counts.get(state, 0) + 1
            if state == "differs":
                print("kept, differs from its source:", rel)
            size = plan[rel].stat().st_size
            manifest[rel.as_posix()] = {"bytes": size, "sha256": sha}
            before, done = done, done + size
            if done // (5 << 30) != before // (5 << 30):
                print(f"{done / 2**30:.0f} GB", flush=True)
    manifest_path.write_text(json.dumps(manifest, indent=0, sort_keys=True))
    print("finished", counts)


if __name__ == "__main__":
    main()
