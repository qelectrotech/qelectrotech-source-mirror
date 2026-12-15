# Code signing policy / Politique de signature de code

## English

The Windows MSI installer of QElectroTech is digitally signed and checked by an anti-malware scan, so that Windows can verify who published it and that it was not modified after the build.

**Free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org).**

### What is signed

- Only the Windows MSI installer, built by the project's own GitHub Actions workflow from the official source code at https://github.com/qelectrotech/qelectrotech-source-mirror. The other Windows downloads (the .exe installer and the portable archive) are not signed.
- Nothing is signed from a developer's computer, and nothing other than QElectroTech's own installer is signed under this certificate.
- Signing requests are triggered by the release/nightly workflow; the private key never leaves SignPath's infrastructure.
- The installer is checked by an anti-malware scan as part of the signing process.

### Thanks

A big thank you to [SignPath.io](https://signpath.io) and the [SignPath Foundation](https://signpath.org) for providing free code signing to the QElectroTech project. Their support helps our Windows users install QElectroTech with confidence.

### Team roles

| Role | Who |
|---|---|
| Committers and reviewers | [ispyisail](https://github.com/ispyisail) (Shane), [Joshua-cla](https://github.com/Joshua-cla) (Joshua), [plc-user](https://github.com/plc-user) |
| Approvers (authorise each signing) | [scorpio810](https://github.com/scorpio810) (Laurent) |

### Privacy policy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.
QElectroTech only opens links (documentation, forum, download pages) in the user's web browser when the user clicks on them.

### Reporting a problem

If you believe a signed QElectroTech binary is malicious or was signed by mistake, please contact the maintainers (https://qelectrotech.org, or an issue on the GitHub project).

---

## Français

L'installateur MSI Windows de QElectroTech est signé numériquement et vérifié par une analyse antimalware, afin que Windows puisse vérifier qui l'a publié et qu'il n'a pas été modifié après sa compilation.

**Signature de code gratuite fournie par [SignPath.io](https://signpath.io), certificat de la [SignPath Foundation](https://signpath.org).**

### Ce qui est signé

- Uniquement l'installateur MSI Windows, compilé par le workflow GitHub Actions du projet à partir du code source officiel : https://github.com/qelectrotech/qelectrotech-source-mirror. Les autres téléchargements Windows (l'installateur .exe et l'archive portable) ne sont pas signés.
- Rien n'est signé depuis l'ordinateur d'un développeur, et rien d'autre que l'installateur de QElectroTech n'est signé avec ce certificat.
- Les demandes de signature sont déclenchées par le workflow de version/nightly ; la clé privée ne quitte jamais l'infrastructure de SignPath.
- L'installateur est vérifié par une analyse antimalware dans le cadre du processus de signature.

### Remerciements

Un grand merci à [SignPath.io](https://signpath.io) et à la [SignPath Foundation](https://signpath.org) pour la signature de code gratuite offerte au projet QElectroTech. Leur soutien permet à nos utilisateurs Windows d'installer QElectroTech en toute confiance.

### Rôles de l'équipe

| Rôle | Qui |
|---|---|
| Contributeurs et relecteurs | [ispyisail](https://github.com/ispyisail) (Shane), [Joshua-cla](https://github.com/Joshua-cla) (Joshua), [plc-user](https://github.com/plc-user)|
| Approbateurs (autorisent chaque signature) | [scorpio810](https://github.com/scorpio810) (Laurent) |

### Politique de confidentialité

Ce programme ne transfère aucune information vers d'autres systèmes en réseau, sauf si l'utilisateur, ou la personne qui l'installe ou l'utilise, le demande expressément.
QElectroTech se contente d'ouvrir des liens (documentation, forum, pages de téléchargement) dans le navigateur de l'utilisateur lorsque celui-ci clique dessus.

### Signaler un problème

Si vous pensez qu'un binaire QElectroTech signé est malveillant ou a été signé par erreur, contactez les mainteneurs (https://qelectrotech.org, ou une issue sur le projet GitHub).
