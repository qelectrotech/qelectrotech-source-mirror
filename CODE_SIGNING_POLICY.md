# Code signing policy / Politique de signature de code

## English

The Windows MSI installer of QElectroTech is digitally signed so that Windows can verify who published it and that it was not modified after the build.

**Free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org).**

### What is signed

- Only the Windows MSI installer, built by the project's own GitHub Actions workflow from the official source code at https://github.com/qelectrotech/qelectrotech-source-mirror. The other Windows downloads (the .exe installer and the portable archive) are not signed.
- Nothing is signed from a developer's computer, and nothing other than QElectroTech's own installer is signed under this certificate.
- Signing requests are triggered by the release/nightly workflow; the private key never leaves SignPath's infrastructure.

### Team roles

| Role | Who |
|---|---|
| Committers and reviewers | [Contributors of the project](https://github.com/qelectrotech/qelectrotech-source-mirror/graphs/contributors) |
| Approvers (authorise each signing) | [scorpio810](https://github.com/scorpio810) (Laurent), [ispyisail](https://github.com/ispyisail) (Shane), [Joshua-cla](https://github.com/Joshua-cla) (Joshua), [plc-user](https://github.com/plc-user) |

### Privacy policy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.
QElectroTech only opens links (documentation, forum, download pages) in the user's web browser when the user clicks on them.

### Reporting a problem

If you believe a signed QElectroTech binary is malicious or was signed by mistake, please contact the maintainers (https://qelectrotech.org, or an issue on the GitHub project).

---

## Français

L'installateur MSI Windows de QElectroTech est signé numériquement, afin que Windows puisse vérifier qui l'a publié et qu'il n'a pas été modifié après sa compilation.

**Signature de code gratuite fournie par [SignPath.io](https://signpath.io), certificat de la [SignPath Foundation](https://signpath.org).**

### Ce qui est signé

- Uniquement l'installateur MSI Windows, compilé par le workflow GitHub Actions du projet à partir du code source officiel : https://github.com/qelectrotech/qelectrotech-source-mirror. Les autres téléchargements Windows (l'installateur .exe et l'archive portable) ne sont pas signés.
- Rien n'est signé depuis l'ordinateur d'un développeur, et rien d'autre que l'installateur de QElectroTech n'est signé avec ce certificat.
- Les demandes de signature sont déclenchées par le workflow de version/nightly ; la clé privée ne quitte jamais l'infrastructure de SignPath.

### Rôles de l'équipe

| Rôle | Qui |
|---|---|
| Contributeurs et relecteurs | [Contributeurs du projet](https://github.com/qelectrotech/qelectrotech-source-mirror/graphs/contributors) |
| Approbateurs (autorisent chaque signature) | [scorpio810](https://github.com/scorpio810) (Laurent), [ispyisail](https://github.com/ispyisail) (Shane), [Joshua-cla](https://github.com/Joshua-cla) (Joshua), [plc-user](https://github.com/plc-user) |

### Politique de confidentialité

Ce programme ne transfère aucune information vers d'autres systèmes en réseau, sauf si l'utilisateur, ou la personne qui l'installe ou l'utilise, le demande expressément.
QElectroTech se contente d'ouvrir des liens (documentation, forum, pages de téléchargement) dans le navigateur de l'utilisateur lorsque celui-ci clique dessus.

### Signaler un problème

Si vous pensez qu'un binaire QElectroTech signé est malveillant ou a été signé par erreur, contactez les mainteneurs (https://qelectrotech.org, ou une issue sur le projet GitHub).
