# Contributing

## Branches

- `main` is what has been released. Every commit on it passes all tests.
- `develop` is where work comes together. Branch from it and open pull requests into it.

## Checks

```sh
make test                      # tests and examples, on Linux or Mac
cmake -B build && cmake --build build --config Release && ctest --test-dir build -C Release   # anywhere
python3 docs/check_snippets.py # every C block in the docs compiles
cd docs && npm ci && npm run build
```

GitHub runs all of these on every pull request, with the sanitizers and an emulated big-endian PowerPC as well.

`box2d_math.inl` is generated. Do not edit it. Change `tools/import_box2d.py` and run it on a Box2D checkout.

The API reference is generated from the comments in `unboxed2d.h`, so change it there.

## Releasing

1. On `develop`, set `UB_VERSION` in `unboxed2d.h` and add a section to `CHANGELOG.md`.
2. Open a pull request from `develop` into `main` and merge it with a merge commit.
3. Tag `main`: `git tag v0.2.0 && git push origin v0.2.0`.

The release workflow checks that the tag matches `UB_VERSION`, runs every test, and publishes a release with the changelog section and a zip of the files to copy.
