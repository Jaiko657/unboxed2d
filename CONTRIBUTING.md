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

`single_header/unboxed2d.h` is generated. Run `make single` after changing the library, and commit the result.

`box2d_math.inl` is generated too. Do not edit it. Change `tools/import_box2d.py` and run it on a Box2D checkout.

The API reference is generated from the comments in `unboxed2d.h`, so change it there.

## Releasing

1. On `develop`, set `UB_VERSION` in `unboxed2d.h` and add a section to `CHANGELOG.md`.
2. Open a pull request from `develop` into `main` and merge it with a merge commit.
3. Open the [Release workflow](https://github.com/Jaiko657/unboxed2d/actions/workflows/release.yml) and press **Run workflow** on `main`. Pushing a tag such as `v0.2.0` does the same.

The release workflow runs every test, checks that the tag, `UB_VERSION` and the changelog agree, and publishes a release with the changelog section and the files to copy.
