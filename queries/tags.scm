; Headlines are the sections of an Org document, named by their text. Named targets are the
; `CUSTOM_ID` of a headline's property drawer and the `#+NAME:` of a block.

(headline item: (item) @name) @definition.section

((property name: (expr) @local.scope value: (value) @name) @definition.label
  (#match? @local.scope "^[Cc][Uu][Ss][Tt][Oo][Mm]_[Ii][Dd]$"))

((block directive: (directive name: (expr) @local.scope value: (value) @name) @definition.label)
  (#match? @local.scope "^[Nn][Aa][Mm][Ee]$"))
