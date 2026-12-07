# Nebula LSP & Language Bindings

This directory contains editor integrations for the Nebula language (`.ne`) and `nbu-lsp`.

## Prerequisites
Build `nbu-lsp`:
```bash
cmake -B build && cmake --build build --target nbu-lsp
```
The binary will be at `build/src/nbu_lsp/nbu-lsp`.

## Neovim
1. Copy or symlink `neovim/syntax/nebula.vim` to `~/.config/nvim/syntax/nebula.vim`.
2. Source or require `neovim/nebula.lua` in your `init.lua`:
   ```lua
   dofile("/path/to/NebulaCompiler/lspBinding/neovim/nebula.lua")
   ```
   (Set `vim.g.nebula_lsp_path = "/path/to/nbu-lsp"` if `nbu-lsp` is not in `$PATH`.)

## VS Code
1. Open `lspBinding/vscode/` and run:
   ```bash
   npm install
   ```
2. Either symlink `lspBinding/vscode/` into `~/.vscode/extensions/nebula-lang` or open it in VS Code and press `F5` to launch an Extension Development Host.
3. Set `"nebula.lsp.path"` in VS Code settings to the path of `nbu-lsp` if it is not in `$PATH`.
