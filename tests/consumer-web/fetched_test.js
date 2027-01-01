// Serves the .hrt files, downloads them into the memory of the program, as README.md says ("In a web
// project"), and reads a string of the app there.
//   node fetched_test.js <fetched.js> <framework.hrt> <app.hrt>
"use strict";
const fs = require("fs");
const http = require("http");
const path = require("path");

async function addHrt(app, url) {
  const response = await fetch(url);
  const size = Number(response.headers.get("Content-Length"));
  const data = app._malloc(size);
  if (data === 0) throw new Error(`no memory for ${url}`);
  let at = 0;
  for (const reader = response.body.getReader(); ; ) {
    const { done, value } = await reader.read();
    if (done) break;
    if (at + value.length > size) throw new Error(`${url} has more than its Content-Length`);
    app.HEAPU8.set(value, data + at);  // app.HEAPU8 is another one after the memory grows.
    at += value.length;
  }
  return app._add_hrt(data, at) === 1;
}

async function main([program, ...files]) {
  const server = http.createServer((request, response) => {
    const file = files[Number(request.url.slice(1))];
    response.setHeader("Content-Length", fs.statSync(file).size);
    response.setHeader("Connection", "close");
    fs.createReadStream(file).pipe(response);
  });
  await new Promise((listening) => server.listen(0, "127.0.0.1", listening));

  const app = await require(path.resolve(program))();
  for (const i of files.keys()) {
    if (!(await addHrt(app, `http://127.0.0.1:${server.address().port}/${i}`))) {
      throw new Error(`${files[i]} does not load`);
    }
  }
  server.close();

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
