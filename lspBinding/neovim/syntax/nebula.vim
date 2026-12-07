" Vim syntax file for Nebula (.ne)
if exists("b:current_syntax")
  finish
endif

syn keyword nebulaKeyword return if else for enum struct asm
syn keyword nebulaType int8 int16 int32 int64 uint8 uint16 uint32 uint64 float32 float64 vaddr paddr void
syn keyword nebulaBuiltin read8 read16 read32 read64 write8 write16 write32 write64

syn match nebulaComment "//.*$"
syn region nebulaComment start="/\*" end="\*/"
syn match nebulaNumber "\<\d\+\(\.\d\+\)\?\>"
syn match nebulaOperator "::\|==\|!=\|<=\|>=\|<<\|>>\|&&\|||\|\^\^\|[+\-*/%&|^!<>=]"

hi def link nebulaKeyword Keyword
hi def link nebulaType Type
hi def link nebulaBuiltin Function
hi def link nebulaComment Comment
hi def link nebulaNumber Number
hi def link nebulaOperator Operator

let b:current_syntax = "nebula"
