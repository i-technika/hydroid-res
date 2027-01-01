// Serves the .hrt files, downloads them into the memory of the program, as README.md says ("In a
// web project"), and reads a string of the app there.
//   node fetched_test.js <fetched.js> <framework.hrt> <app.hrt> [<what its main() prints>]
"use strict";
const fs = require("fs");
const http = require("http");
const path = require("path");
const zlib = require("zlib");

async function addHrt(app, url) {
  const response = await fetch(url);
  const size = Number(response.headers.get("Content-Length"));
  const data = app._malloc(size);
  if (data === 0) throw new Error(`no memory for ${url}`);
  let at = 0;
  try {
    for (const reader = response.body.getReader(); ; ) {
      const { done, value } = await reader.read();
      if (done) break;
      if (at + value.length > size) throw new Error(`${url} has more than its Content-Length`);
      app.HEAPU8.set(value, data + at);  // app.HEAPU8 is another one after the memory grows.
      at += value.length;
    }
  } catch (error) {
    app._free(data);
    throw error;
  }
  // From here on the library frees them, also where this fails.
  return app._add_hrt(data, at) === 1;
}

async function main([program, framework, app_hrt, printed = ""]) {
  const files = [framework, app_hrt];
  const server = http.createServer((request, response) => {
    const [index, how] = request.url.slice(1).split("?");
    const bytes = fs.readFileSync(files[Number(index)]);
    response.setHeader("Connection", "close");
    if (how === "gzip") {
      response.setHeader("Content-Encoding", "gzip");
      response.end(zlib.gzipSync(bytes, { level: 1 }));  // Node gives it the Content-Length.
    } else if (how === "cut") {
      response.setHeader("Content-Length", bytes.length);
      response.write(bytes.subarray(0, bytes.length / 2), () => response.destroy());
    } else {
      response.end(bytes);
    }
  });
  await new Promise((listening) => server.listen(0, "127.0.0.1", listening));

  const lines = [];
  const app = await require(path.resolve(program))({ print: (line) => lines.push(line) });
  if (lines.join("\n") !== printed) throw new Error(`it printed '${lines}', not '${printed}'`);

  const url = `http://127.0.0.1:${server.address().port}`;
  // What fails leaves no memory behind, which the size of it below would show.
  for (const how of ["cut", "gzip"]) {
    const failed = await addHrt(app, `${url}/0?${how}`).then(() => null, (error) => error);
    if (!failed) throw new Error(`${how}: it loads`);
    console.log(`${how}: ${failed.message}`);
  }
  for (const i of files.keys()) {
    if (!(await addHrt(app, `${url}/${i}`))) throw new Error(`${files[i]} does not load`);
  }
  server.close();
  server.closeAllConnections();

  const text = app.UTF8ToString(app._hello());
  if (text !== "Hello") throw new Error(`string/hello is '${text}'`);
  // There is no room for a second one of the framework.
  const sizes = files.map((file) => fs.statSync(file).size);
  const heap = app.HEAPU8.length;
  console.log(`${text}: ${sizes.join(" + ")} bytes of files in ${heap} bytes of memory`);
  if (heap >= 2 * sizes[0]) throw new Error("the files are in memory twice");
}

main(process.argv.slice(2)).catch((error) => {
  console.error(error);
  process.exit(1);
});
