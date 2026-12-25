# tree-sitter-org

[![CI](https://github.com/grammar-grove/tree-sitter-org/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-org/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Org, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Forked from [emiasims/tree-sitter-org](https://github.com/emiasims/tree-sitter-org) with its history. Upstream changes are
merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced commit.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

Up to 200 nested lists and 200 nested headlines are recognized; deeper markers parse as text.

## Limitations

These are errors, although Org reads them as text or nests them, because the grammar matches block and drawer
delimiters by token and not by name:

- A `#+begin_` or `:NAME:` line without its end, or a `#+end_` line without its beginning.
- A block holding the `#+end_` of another block, such as `#+END_SRC` inside an example block.
- A line starting with `#+` that is not a keyword (`#+` alone, or a name without a colon).

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## License

[MIT](LICENSE), with the upstream authors' copyright retained.
