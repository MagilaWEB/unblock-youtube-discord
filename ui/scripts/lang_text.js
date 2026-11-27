/**
 * Converts the localization id to text from the localization file.
 *
 * The C++ widget tree is built only after this pass finishes: a DOM write that
 * races it can be dropped while C++ still believes the node exists (the DNS
 * page showed a partial list on some launches). C++ exposes CPPDomReady for
 * that; see Ui::_buildUi.
 */

window.__langTextReady = (async () => {
    if (!RUN_CPP) return;

    const list_tex = document.querySelectorAll(".text");
    for (const element of list_tex) {
        element.innerHTML = await saucer.exposed.CPPLangText(element.innerHTML);
        element.textContent = element.innerHTML;
    }

    // About tab + topbar brand: show the app version injected by C++ (window.VERSION_APP).
    if (window.VERSION_APP) {
        const version = document.getElementById("about_version_value");
        if (version) version.textContent = "v" + window.VERSION_APP;
        const brand = document.getElementById("brand_version_value");
        if (brand) brand.textContent = "v" + window.VERSION_APP;
    }
})();

function __cppDomReady() {
    if (window.saucer && window.saucer.exposed && window.saucer.exposed.CPPDomReady)
        window.saucer.exposed.CPPDomReady();
}

// Build after the pass, plus a safety net in case it ever stalls.
window.__langTextReady.finally(__cppDomReady);
window.setTimeout(__cppDomReady, 3000);
