import { createApp } from 'vue'
import Plugin from './Plugin.vue'
import '../style.css'

const app = document.getElementById('app')
createApp(Plugin, { id: app.dataset.plugin }).mount(app)
