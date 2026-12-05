// Development only: npm install --prefix <directory> prettier@2.8.8
// mathjax-full@3.2.2 esbuild@0.25.12, then NODE_PATH=<directory>/node_modules
// node tools/bundle-document-tools.cjs. Normal application builds need none of these.
const fs = require("fs");
const path = require("path");
const esbuild = require("esbuild");
const destination = path.resolve(__dirname, "../third_party/document-js");
fs.mkdirSync(destination, { recursive: true });
for (const file of ["standalone.js", "parser-babel.js"]) {
  fs.copyFileSync(require.resolve("prettier/" + file), path.join(destination, file));
}
fs.copyFileSync(require.resolve("prettier/LICENSE"), path.join(destination, "Prettier-LICENSE"));
fs.copyFileSync(require.resolve("mathjax-full/LICENSE"), path.join(destination, "MathJax-LICENSE"));
esbuild.buildSync({
  stdin: {
    contents: `
      const {mathjax} = require("mathjax-full/js/mathjax.js");
      const {TeX} = require("mathjax-full/js/input/tex.js");
      const {SVG} = require("mathjax-full/js/output/svg.js");
      const {liteAdaptor} = require("mathjax-full/js/adaptors/liteAdaptor.js");
      const {RegisterHTMLHandler} = require("mathjax-full/js/handlers/html.js");
      const {AllPackages} = require("mathjax-full/js/input/tex/AllPackages.js");
      const adaptor = liteAdaptor();
      RegisterHTMLHandler(adaptor);
      // No HTML, URL, dynamic require, or user-defined package loading.
      const packages = AllPackages.filter(p => !["html", "require", "autoload"].includes(p));
      const document = mathjax.document("", {
        InputJax: new TeX({packages, maxBuffer: 16384, maxMacros: 1000}),
        OutputJax: new SVG({fontCache: "none"})
      });
      globalThis.nsMath = (text, display) => {
        const node = document.convert(text, {display, em: 16, ex: 8, containerWidth: 800});
        const svg = adaptor.firstChild(node);
        const box = adaptor.getAttribute(svg, "viewBox").split(/\\s+/).map(Number);
        const width = Math.max(1, Math.ceil(box[2] * 16 / 1000));
        const height = Math.max(1, Math.ceil(box[3] * 16 / 1000));
        adaptor.setAttribute(svg, "width", width);
        adaptor.setAttribute(svg, "height", height);
        return adaptor.outerHTML(svg).replace(/currentColor/g, "#202020");
      };
    `,
    resolveDir: path.dirname(require.resolve("mathjax-full/package.json")),
  },
  bundle: true,
  minify: true,
  platform: "neutral",
  format: "iife",
  outfile: path.join(destination, "math.js"),
  nodePaths: [path.dirname(path.dirname(require.resolve("mathjax-full/package.json")))],
});
fs.writeFileSync(path.join(destination, "format.js"), `
globalThis.nsFormat = (text, indent) => prettier.format(text, {
  parser: "babel", plugins: prettierPlugins, tabWidth: indent,
  endOfLine: "lf", printWidth: 100
});
`);
