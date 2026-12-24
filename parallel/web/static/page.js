"use strict";

const byId = (id) => document.getElementById(id);
const MIB = 2 ** 20;
const PHASES = [
  ["index_s", "Finding the chunks"],
  ["max_read_s", "Reading (slowest process)"],
  ["max_codec_s", "Snappy and checksums (slowest process)"],
  ["rank0_comm_s", "Process 0 receiving"],
  ["rank0_write_s", "Process 0 writing"],
];
let settings;

function formatTime(seconds) {
  if (seconds >= 1) return `${seconds.toFixed(2)} s`;
  return `${(seconds * 1000).toFixed(seconds < 0.01 ? 2 : 1)} ms`;
}

function formatSize(bytes) {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < MIB) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / MIB).toFixed(1)} MiB`;
}

function count(number, word) {
  return `${number} ${word}${number === 1 ? "" : word.endsWith("s") ? "es" : "s"}`;
}

/** Creates an element. Text is never read as HTML. */
function element(tag, text) {
  const node = document.createElement(tag);
  node.textContent = text;
  return node;
}

function setBusy(busy) {
  byId("controls").disabled = busy;
  byId("benchmark").disabled = busy;
  byId("working").hidden = !busy;
}

function showWork(text, part) {
  byId("working-text").textContent = text;
  if (part === undefined) byId("progress").removeAttribute("value");
  else byId("progress").value = part;
}

function showError(text) {
  byId("error").textContent = text;
  byId("error").hidden = false;
}

function clearOldResults() {
  // The server deletes the previous result when a new job starts.
  byId("error").hidden = true;
  byId("result").hidden = true;
  byId("graphs").replaceChildren();
}

/** Sends a request with upload progress, which fetch() does not report. */
function post(address, body) {
  return new Promise((resolve, reject) => {
    const request = new XMLHttpRequest();
    request.open("POST", address);
    request.responseType = "json";
    request.upload.onprogress = (event) => {
      if (event.loaded < event.total) {
        showWork("Copying the file to the server", event.loaded / event.total);
      } else {
        showWork("Working");
      }
    };
    request.onerror = () => reject(new Error("The server does not answer."));
    request.onload = () => {
      if (request.status === 202) resolve(request.response);
      else reject(new Error(request.response?.error ?? `Error ${request.status}`));
    };
    request.send(body);
  });
}

async function waitFor(job, onProgress) {
  let pause = 50;
  while (job.state === "running") {
    await new Promise((resolve) => setTimeout(resolve, pause));
    pause = Math.min(pause * 1.5, 1000);
    const response = await fetch(`/api/jobs/${job.id}`);
    job = await response.json();
    if (!response.ok) throw new Error(job.error);
    onProgress(job.progress);
  }
  if (job.state === "failed") throw new Error(job.error);
  return job;
}

function showResult(job, name) {
  const r = job.result;
  const compressing = r.op === "compress";
  const original = compressing ? r.in_bytes : r.out_bytes;
  const compressed = compressing ? r.out_bytes : r.in_bytes;
  const share = original ? ` (${((100 * compressed) / original).toFixed(1)}%)` : "";
  byId("result-title").textContent =
    `${compressing ? "Compressed" : "Decompressed"} ${name}`;
  const numbers = [
    ["Time", formatTime(r.elapsed_s)],
    ["Speed", `${r.mib_per_s.toFixed(0)} MiB/s`],
    ["Original size", formatSize(original)],
    ["Compressed size", formatSize(compressed) + share],
  ];
  byId("numbers").replaceChildren(
    ...numbers.map(([term, value]) => {
      const group = document.createElement("div");
      group.append(element("dt", term), element("dd", value));
      return group;
    }),
  );
  const used = [count(r.ranks, "process"), `${count(r.batch, "chunk")} per message`];
  if (compressing) used.splice(1, 0, `up to ${r.chunk_kib} KiB per chunk`);
  byId("used").textContent = `Used ${used.join(", ")}.`;
  byId("phases").replaceChildren(
    ...PHASES.map(([key, label]) => {
      const row = document.createElement("tr");
      const heading = element("th", label);
      heading.scope = "row";
      row.append(heading, element("td", formatTime(r[key])));
      return row;
    }),
  );
  byId("download").href = `/api/jobs/${job.id}/file`;
  byId("result").hidden = false;
}

async function run(work) {
  clearOldResults();
  showWork("Starting");
  setBusy(true);
  try {
    await work();
  } catch (error) {
    showError(error.message);
  } finally {
    setBusy(false);
  }
}

byId("form").addEventListener("submit", (event) => {
  event.preventDefault();
  const file = byId("file").files[0];
  if (!file) return showError("Choose a file first.");
  if (file.size > settings.max_upload_bytes) {
    return showError(
      `The file is larger than ${settings.max_upload_bytes / 2 ** 30} GiB. ` +
        "Use the command line for it.",
    );
  }
  const query = new URLSearchParams({
    operation: event.submitter?.value ?? "compress",
    name: file.name,
    processes: byId("processes").value,
    chunk_kib: byId("chunk").value,
    batch: byId("batch").value,
  });
  return run(async () => {
    const job = await post(`/api/jobs?${query}`, file);
    showResult(await waitFor(job, () => showWork("Working")), file.name);
  });
});

byId("benchmark").addEventListener("click", () =>
  run(async () => {
    const started = await post("/api/benchmark");
    const job = await waitFor(started, (text) => showWork(`Measuring ${text}`));
    byId("graphs").replaceChildren(
      ...job.graphs.map((name) => {
        const image = document.createElement("img");
        image.src = `/api/jobs/${job.id}/graphs/${name}`;
        image.alt = `Graph: ${name.replace(".png", "").replaceAll("-", " ")}`;
        return image;
      }),
    );
  }),
);

async function loadSettings() {
  settings = await (await fetch("/api/settings")).json();
  byId("processes").value = settings.default_processes;
  byId("processes").max = settings.max_processes;
  byId("processes-note").textContent = `1 to ${settings.max_processes}`;
  byId("batch").value = settings.default_batch;
  byId("batch").max = settings.max_batch;
  for (let size = settings.max_chunk_kib; size >= 1; size /= 2) {
    byId("chunk").add(new Option(`${size} KiB`, size));
  }
  setBusy(false);
}

loadSettings().catch(() => showError("The server does not answer."));
