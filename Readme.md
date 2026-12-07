# HTime

HTime is a firmware extension for the HackRF One, the open-hardware/open-source
SDR by [Great Scott Gadgets](https://www.greatscottgadgets.com/hackrf/one/).
HTime provides the HackRF SDR with the
capability to perform timed commands and a precise phase synchronization
of internal clocks (sampling, MCU, output) for the best timing performance.
HTime is developed by Fabrizio Pollastri.

The `htime2` branch ports HTime to the Great Scott Gadgets codebase that supports
both HackRF One and HackRF Pro. The original `htime` branch remains available for
the pre-Pro HackRF One codebase.

| Great Scott Gadgets codebase | HTime branch | HackRF One R9 | HackRF One R10 | HackRF Pro |
| --- | --- | --- | --- | --- |
| Pre-Pro HackRF One codebase, through R10 | `htime` | HTime clock path documented | Firmware recognizes R10. HTime testing is unconfirmed. | Not Supported |
| Newer codebase with HackRF One and HackRF Pro support | `htime2` | HTime tested | HTime tested | Supported. HTime Untested. |

Great Scott Gadgets added R9 support in v2023.01.1, documented R10 in v2024.02.1,
and introduced HackRF Pro support in v2026.01.1.
[Upstream release notes for R9](https://github.com/greatscottgadgets/hackrf/releases/tag/v2023.01.1),
[R10](https://github.com/greatscottgadgets/hackrf/releases/tag/v2024.02.1), and
[Pro](https://github.com/greatscottgadgets/hackrf/releases/tag/v2026.01.1)
(checked 7 December 2026).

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
