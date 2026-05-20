# HTime

HTime is a firmware extension for the HackRF One, the open-hardware/open-source
SDR by [Great Scott Gadgets](https://www.greatscottgadgets.com/hackrf/one/).
HTime provides the HackRF SDR with the
capability to perform timed commands and a precise phase synchronization
of internal clocks (sampling, MCU, output) for the best timing performance.
HTime is developed by Fabrizio Pollastri.

## Features

* Unix-like time scale, with a resolution of 5 ns
* RX/TX sampling synchronized with the time scale
* Fine time scale/frequency adjust for synchronization with remote reference
  radio signals with a resolution of about 0.25 Hz @ 10 MHz
* No external hardware required
* Host time tool for access to time extension API

For now, HTime works only with a 10 MHz sample rate.

## Build and Install

HTime is developed into a fork of the original HackRF repository, so all
build and install rules for the original HackRF software apply also to
HTime. Please, see the documentation at
<https://github.com/greatscottgadgets/hackrf>

## Documentation

* [HTime — Working Principle](docs_htime/htime.md)
* [HTime USB API](docs_htime/htime_api.md)
* [HTime Tool](docs_htime/htime_tool.md)

All other documentation about the HackRF can be found
[here](https://hackrf.readthedocs.io/en/latest/).

## License

HTime © 2025 documentation by Fabrizio Pollastri is licensed under CC BY-SA 4.0

HTime © 2025 software by Fabrizio Pollastri is licensed under GNU GPL v2.0

--------------------

# Getting Help

Before asking for help with HackRF, check to see if your question is listed on the [troubleshooting page](https://hackrf.readthedocs.io/en/latest/troubleshooting.html).

For assistance with HackRF general use or development, please look at the [issues on the GitHub project](https://github.com/greatscottgadgets/hackrf/issues). This is the preferred place to ask questions so that others may locate the answer to your question in the future.

We invite you to join our community discussions on [Discord](https://discord.gg/rsfMw3rsU8). Note that while technical support requests are welcome here, we do not have support staff on duty at all times. Be sure to also submit an issue on GitHub if you've found a bug or if you want to ensure that your request will be tracked and not overlooked.

If you wish to see past discussions and questions about HackRF, you may also view the [mailing list archives](https://pairlist9.pair.net/pipermail/hackrf-dev/).

GitHub issues on this repository that are labelled "technical support" by Great Scott Gadgets employees can expect a response time of two weeks. We currently do not have expected response times for other GitHub issues or pull requests for this repository. 
