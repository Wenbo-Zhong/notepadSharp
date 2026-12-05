
globalThis.nsFormat = (text, indent) => prettier.format(text, {
  parser: "babel", plugins: prettierPlugins, tabWidth: indent,
  endOfLine: "lf", printWidth: 100
});
