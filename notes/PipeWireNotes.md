![arch](PipeWireDeamonArch.jpg)

Linux Mint is using PipeWire as the audio wiring deamon
what i am after is the Session manager

PipeWire:
	-	Loads a set of modules in a config file
	-	modules provide functionality
	- 	Contains obj factories and a native protocol module on startup
		-	native protocol provides inter-process communication

Session Management:
	-	uses exposed PipeWire obj factories to create objs
		-	objs {device. nodes, ports, links, etc..}
	-	monitors and takes actions to events
	-	Device Enablement:
		-	use device monitor objs ('monitors') SPA plugins
		-	loaded by WirePlumber
			-	discovers avaliable media device and create objs in PipeWire interactable interfaces
		-	Asla Monitors: Enables audio devices
		-	BlueZ monitor: Enables blueooth audio devices

	-	Device Configuration:
		-	configures devices such as uadio devices
			-	organized into 'profiles' and 'routes'

	-	Client Access Control
		-	manages permissions granted to clients

	-	Node Configuration:
		-	fundamental elements in media processing; cannot be linked when they are created but session manager handles properties, metadata, and configuration

	-	Link Management
		-	Session manager decides how to link nodes together for media to flow through
		-	Audio playback stream nodes needs to be linked to an audop output device node
		-	the session manager creates thses links and monitor their conditions so dynamic linking is possible
		-	



PipeWire Session Manager:
framework that llows devices and applications to exchange data:
	-	PipeWire provides a mdeia graph consisting of devices, nodes, amd ports.
	-	Session manager decideds linkage between elements
	-	Most applicable os probably PipeWire Mdeia Session:
		-	Session manager eg: https://gitlab.freedesktop.org/pipewire/media-session
			-	NVM use wire plumber


DOCS:https://pipewire.pages.freedesktop.org/wireplumber/
WirePlumber: 
	-	wraps PipeWire api

Exploration: https://bootlin.com/blog/an-introduction-to-pipewire/
![arch](PipeWireDaemonSchema.jpg)
	-	utilize pulseaudio api for audio sinks for fanning out client processes
	-	Real time cases when data is added to a buffer previous data needs to be consumed before new data gets added, the pull  method allows the system to monitor the shared buffer state and singal the producer befoe the shared buffer gets empty. this gaurentees data that is up to date as possible as it was generated as late as possible
	-	PipeWire daemon handles signaling of nodes, these are woken and filled a shared memory buffer and pass it onto its target nodes; those nodes take the output as input as described by link objects
	-	Graph state of PipeWire Daemon handles core obj. Fundamentally clients will communicate with the core using IPC and create objs  which can be exported(tells the core and its registry to becomes apart of the graph state)
		-	every obj has : unique ID, Perm flags, obj type, string key-value pairs of properties, methods and event types
	-	OBJ TYPES{
		-	Core: only one core that handles the registry ID:0
		-	Client: Representation of an open connection with a client
		-	Module: Shared Obj to add functionality to a PipeWire Client, initialisation function that gets called when the module gets loaded. Modules a re loaded in the core rpocess or in any client processes. Clients do not export to the registry the modules they load
		-	Node: Produces and/or consumer of data. has both input and output port objects, these ports can be connected using link objects to create the graph structure
		-	Link: connects two ports of opposite direction together, ie a graph edge
		-	Device: represents a APi, these are used to create nodes and other devices. Devices have configurable profiles
		-	Factory: an OBJ which creates other OBJs of a certain type id declared. Most often delivered as a modules which keeps it alive and accessible for clients
		-	Session: represents the session manager, exposses apis through the pipewire communication methods, 
		-	Endpoint: 
	}



What do we need: 
	Connect to the PipeWire core.
	Enumerate the registry (pw_registry).
	Listen for PW_TYPE_INTERFACE_Node objects.
	Inspect each node's properties.
	Match on something like:
	application.process.binary == "firefox"
	application.name == "Firefox"
	media.role == "Music" (if appropriate)
	Create an additional link from that node to your analysis node.
