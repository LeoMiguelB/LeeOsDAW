# Using Plugins

## Hosting Plugins

### Plugin Browser
- Press **gb** to toggle the Browser pane
- Use **/** to fuzzy-search plugin names
- Navigate with arrow keys or vi motions
- Select a plugin to load it into a channel

### Detaching Plugin GUIs
- **Ctrl+Shift+D** - Toggle attached/detached mode for a plugin
- Detached plugins appear as separate windows
- Use **[go]** on a plugin slot to pop out its native GUI
- Focus returns to Normal mode when the plugin window is closed

### Plugin Parameters
- Hosted plugin parameters are visible in the Headless Plugin Parameters view
- Use **Ctrl+Esc** to quickly return focus to the DAW workspace
- Parameter values can be automated via the modulation matrix

## Plugin Formats
- **VST3** - Latest VST standard, full featured
- **LV2** - Open source standard, good for Linux
- **CLAP** - New standard with modern features

## Managing Plugins
- **:scan** - Scan plugin directories for new plugins
- **:paths** - Manage plugin search paths
- Blacklisted plugins can be cleared with **:clear_blacklist**