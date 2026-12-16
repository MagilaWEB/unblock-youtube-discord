const list_nav = document.querySelectorAll(".nav li a");

list_nav.forEach(element => {
	eventClick(element);
});

function eventClick(element) {
	element.addEventListener("click", (ev) => {
		// Prevent the real fragment navigation: WebView2 reports it as
		// NavigationStarting, saucer then marks the DOM as not-loaded and no
		// DOMContentLoaded ever restores it (same document) — every later
		// C++->JS call would queue forever with no error. Tab switching and
		// URL cosmetics are handled manually below.
		if (ev) ev.preventDefault();

		const hash = document.querySelector(element.hash);
		if (hash) {
			list_nav.forEach(element => {
				let hash_element = document.querySelector(element.hash);
				if (hash_element)
					hash_element.classList.remove("active");
			});

			hash.classList.add("active");

			// The status lines are written while their tab is hidden and WebView2
			// does not repaint a hidden subtree: ask C++ to re-assert them now
			// that the tab is visible.
			if (RUN_CPP && window.saucer && saucer.exposed && saucer.exposed.CPPActiveTab)
				saucer.exposed.CPPActiveTab(element.hash);

			let active_teg_a = document.querySelector("#active");
			if (active_teg_a)
				active_teg_a.removeAttribute("id");

			element.id = "active";

			try {
				if (element.hash) history.pushState(null, "", element.hash);
			} catch (_) {}

			// Tabs scroll inside the canvas, not the document: bring the
			// freshly shown view back to the top.
			setTimeout(() => {
				const canvas = document.querySelector('.canvas');
				if (canvas) canvas.scrollTo({ top: 0, behavior: 'smooth' });
				else window.scrollTo({ top: 0, behavior: 'smooth' });
			}, 0);
		}
	})
}