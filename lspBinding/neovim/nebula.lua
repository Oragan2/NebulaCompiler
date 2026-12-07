-- Nebula filetype & nbu-lsp configuration for Neovim

vim.filetype.add({
  extension = {
    ne = "nebula",
  },
})

local lsp_cmd = { vim.g.nebula_lsp_path or "nbu-lsp" }

-- Neovim 0.11+ native vim.lsp.config
if vim.lsp and vim.lsp.config then
  vim.lsp.config("nbu_lsp", {
    cmd = lsp_cmd,
    filetypes = { "nebula" },
    root_markers = { "CMakeLists.txt", ".git" },
  })
  vim.lsp.enable("nbu_lsp")
else
  -- Fallback for older Neovim with nvim-lspconfig
  local ok_configs, configs = pcall(require, "lspconfig.configs")
  local ok_lsp, lspconfig = pcall(require, "lspconfig")
  if ok_configs and ok_lsp then
    if not configs.nbu_lsp then
      configs.nbu_lsp = {
        default_config = {
          cmd = lsp_cmd,
          filetypes = { "nebula" },
          root_dir = lspconfig.util.root_pattern("CMakeLists.txt", ".git"),
          single_file_support = true,
        },
      }
    end
    lspconfig.nbu_lsp.setup({})
  end
end

-- Enable inlay hints & standard LSP keymaps when nbu-lsp attaches
vim.api.nvim_create_autocmd("LspAttach", {
  group = vim.api.nvim_create_augroup("NebulaLspAttach", { clear = true }),
  callback = function(ev)
    local client = vim.lsp.get_client_by_id(ev.data.client_id)
    if not client or client.name ~= "nbu_lsp" then
      return
    end

    if vim.lsp.inlay_hint then
      vim.lsp.inlay_hint.enable(true, { bufnr = ev.buf })
    end

    local opts = { buffer = ev.buf, silent = true }
    vim.keymap.set("n", "gd", vim.lsp.buf.definition, opts)
    vim.keymap.set("n", "gr", vim.lsp.buf.references, opts)
    vim.keymap.set("n", "K", vim.lsp.buf.hover, opts)
    vim.keymap.set("n", "<leader>rn", vim.lsp.buf.rename, opts)
  end,
})
