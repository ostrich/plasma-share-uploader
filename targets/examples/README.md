# Set up an example upload service

In Plasma Share Uploader Settings, choose **Add Target… → Enable a preset**.
Select a template, choose **Set up copy**, then adjust the request for your host.

| Template | What to change |
| --- | --- |
| [Chevereto](chevereto.json) | Replace `example.invalid` with your host. Set `CHEVERETO_API_KEY` in the environment of the app opening Share, or replace the multipart `key` value with a wallet reference. |
| [Pomf](pomf.json) | Replace `example.invalid` with your host. Check that `/files/0/url` contains a complete HTTP or HTTPS URL. Some forks return only a filename. |
| [transfer.sh](transfer-sh.json) | Enter your instance’s upload URL and configure any required authentication. The template expects a plain URL in the response. |
| [vgy.me](vgyme.json) | Confirm the service’s current authentication requirements and file types. Check that `/image` and `/delete` return the share and deletion links. Compatibility is unverified. |

Use **Test → Parse response** with a sample response to check the links.
**Upload test file** sends a real upload. When ready, choose **Enable** and **Save**.
