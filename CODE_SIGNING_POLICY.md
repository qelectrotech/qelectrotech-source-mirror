# Code signing policy / Politique de signature de code

## English

The Windows installers and executables of QElectroTech are digitally signed so that Windows can verify who published them and that they were not modified after the build.

**Free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org).**

### What is signed

- Only the Windows binaries (installer and executables) built by the project's own GitHub Actions workflow from the official source code at https://github.com/qelectrotech/qelectrotech-source-mirror.
- Nothing is signed from a developer's computer, and no third-party binary is signed under this certificate other than the libraries (Qt, KDE Frameworks, SQLite, etc.) shipped inside the QElectroTech package.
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

Les installateurs et exécutables Windows de QElectroTech sont signés numériquement, afin que Windows puisse vérifier qui les a publiés et qu'ils n'ont pas été modifiés après leur compilation.

**Signature de code gratuite fournie par [SignPath.io](https://signpath.io), certificat de la [SignPath Foundation](https://signpath.org).**

### Ce qui est signé

- Uniquement les binaires Windows (installateur et exécutables), compilés par le workflow GitHub Actions du projet à partir du code source officiel : https://github.com/qelectrotech/qelectrotech-source-mirror.
- Rien n'est signé depuis l'ordinateur d'un développeur, et aucun binaire tiers n'est signé avec ce certificat, hormis les bibliothèques (Qt, KDE Frameworks, SQLite, etc.) livrées dans le paquet QElectroTech.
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
