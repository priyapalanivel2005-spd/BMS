const path = require("path");
const express = require("express");

const app = express();
const port = Number(process.env.PORT || 3000);

app.get("/", (request, response) => {
  response.sendFile(path.join(__dirname, "dashboard.html"));
});

app.get("/index.html", (request, response) => {
  response.redirect(302, "/");
});

app.listen(port, "127.0.0.1", () => {
  console.log(`BMS dashboard: http://localhost:${port}`);
});
