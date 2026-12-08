export default {
	scanner: {
		throttle: true,
		samples: 5,
	},
	puppeteerClusterOptions: {
		maxConcurrency: 1,
	},
	puppeteerOptions: {
		args: [
			'--no-sandbox',
			'--disable-dev-shm-usage',
			'--disable-gpu',
			'--disable-background-timer-throttling',
			'--disable-backgrounding-occluded-windows',
			'--disable-renderer-backgrounding',
		],
	},
	lighthouseOptions: {
		onlyCategories: [
			'performance',
			'accessibility',
			'best-practices',
			'seo',
		],
		// mini_httpd serves HTTP only
		skipAudits: [
			'is-on-https',
			'redirects-http',
		],
	},
}
