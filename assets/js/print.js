// The only script on the site. It creates the "Save as PDF" button, so text
// browsers and pages without their stylesheet never show one.
const actions = document.querySelector('[data-print-label]');

// cv.css sets --cv-styled only where the full layout applies.
if (
	actions &&
	typeof window.print === 'function' &&
	getComputedStyle(actions).getPropertyValue('--cv-styled')
) {
	const button = document.createElement('button');

	button.type = 'button';
	button.className = 'btn cv-print';
	button.textContent = actions.dataset.printLabel;
	button.addEventListener('click', () => window.print());
	actions.append(button);
}
