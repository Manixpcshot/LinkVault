// Prefills the popup from the active tab and sends the lv:// request.
const titleEl = document.getElementById("title");
const urlEl = document.getElementById("url");
const colEl = document.getElementById("collection");

(async () => {
  try {
    const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
    if (tab) {
      titleEl.value = tab.title || "";
      urlEl.value = tab.url || "";
    }
  } catch (e) { /* popup still usable manually */ }
  titleEl.focus();
  titleEl.select();
})();

document.getElementById("save").addEventListener("click", () => {
  chrome.runtime.sendMessage({
    action: "save",
    url: urlEl.value.trim(),
    title: titleEl.value.trim(),
    collection: colEl.value.trim(),
  });
  setTimeout(() => window.close(), 350);
});

document.addEventListener("keydown", (e) => {
  if (e.key === "Enter") document.getElementById("save").click();
});
