use crate::strings::UiLang;

pub const SUPPORT_EMAIL: &str = "support@cr1m.net";
pub const SITE_HOME_URL: &str = "https://cr1m.net";
pub const SITE_BUY_URL: &str = "https://cr1m.net/buy";
pub const SITE_LICENSE_URL: &str = "https://cr1m.net/license";
pub const SITE_GITHUB_URL: &str = "https://github.com/HashemGitHuubMaxxing/CR1M-Pro";
pub const SITE_KOFI_URL: &str = "https://ko-fi.com/cr1mm";
pub const SITE_TERMS_URL: &str = "https://cr1m.net/terms";
pub const SITE_PRIVACY_URL: &str = "https://cr1m.net/privacy";
pub const SITE_REFUND_URL: &str = "https://cr1m.net/refund";
pub const SITE_DISCLAIMER_URL: &str = "https://cr1m.net/disclaimer";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PolicyTab {
    Terms = 0,
    Privacy = 1,
    Refund = 2,
    Disclaimer = 3,
}

impl PolicyTab {
    pub const ALL: [PolicyTab; 4] = [
        PolicyTab::Terms,
        PolicyTab::Privacy,
        PolicyTab::Refund,
        PolicyTab::Disclaimer,
    ];

    pub fn from_index(idx: usize) -> Self {
        match idx {
            1 => PolicyTab::Privacy,
            2 => PolicyTab::Refund,
            3 => PolicyTab::Disclaimer,
            _ => PolicyTab::Terms,
        }
    }

    pub const fn canonical_url(self) -> &'static str {
        match self {
            PolicyTab::Terms => SITE_TERMS_URL,
            PolicyTab::Privacy => SITE_PRIVACY_URL,
            PolicyTab::Refund => SITE_REFUND_URL,
            PolicyTab::Disclaimer => SITE_DISCLAIMER_URL,
        }
    }

    pub const fn short_path(self) -> &'static str {
        match self {
            PolicyTab::Terms => "cr1m.net/terms",
            PolicyTab::Privacy => "cr1m.net/privacy",
            PolicyTab::Refund => "cr1m.net/refund",
            PolicyTab::Disclaimer => "cr1m.net/disclaimer",
        }
    }
}

pub struct LegalSection {
    pub heading: &'static str,
    pub paragraphs: &'static [&'static str],
}

pub struct LegalDocument {
    pub title: &'static str,
    pub subtitle: &'static str,
    pub summary_badge: &'static str,
    pub summary_text: &'static str,
    pub sections: &'static [LegalSection],
}

pub struct LegalBundle {
    pub effective_date: &'static str,
    pub license_rules: &'static [&'static str],
    pub terms: LegalDocument,
    pub privacy: LegalDocument,
    pub refund: LegalDocument,
    pub disclaimer: LegalDocument,
}

impl LegalBundle {
    pub fn doc(&self, tab: PolicyTab) -> &LegalDocument {
        match tab {
            PolicyTab::Terms => &self.terms,
            PolicyTab::Privacy => &self.privacy,
            PolicyTab::Refund => &self.refund,
            PolicyTab::Disclaimer => &self.disclaimer,
        }
    }
}

pub fn legal_bundle(lang: UiLang) -> &'static LegalBundle {
    match lang {
        UiLang::Ru => &LEGAL_RU,
        UiLang::Ar => &LEGAL_AR,
        _ => &LEGAL_EN,
    }
}

pub fn legal_doc(lang: UiLang, tab: PolicyTab) -> &'static LegalDocument {
    let b = legal_bundle(lang);
    match tab {
        PolicyTab::Terms => &b.terms,
        PolicyTab::Privacy => &b.privacy,
        PolicyTab::Refund => &b.refund,
        PolicyTab::Disclaimer => &b.disclaimer,
    }
}

static LEGAL_EN: LegalBundle = LegalBundle {
    effective_date: "December 30, 2026",
    license_rules: &[
        "1 active Windows PC at a time, protected by local Windows DPAPI without hardware serial locks (GPU, CPU, motherboard, and BIOS upgrades never lock you out).",
        "Unlimited PC switches over your lifetime with a 24 hour cooldown between consecutive moves.",
        "Zero email signup or login inside CR1M Pro: paste your key once while online and play.",
        "Owner Safe Leak Shield protects genuine buyers from accidental lockout while blocking public key dumps. Need help? Email support@cr1m.net.",
    ],
    terms: LegalDocument {
        title: "Terms of Service",
        subtitle: "Governing access to cr1m.net, the complimentary 15 minute evaluation build, and all CR1M Pro desktop software licenses.",
        summary_badge: "Single PC Lifetime License \u{00B7} Strict No Refund",
        summary_text: "CR1M Pro is built and operated by an independent solo developer as a single PC Windows optimization utility ($12.99 USD standard PayPal & Card checkout, or $9.99 USD with our Instant Direct Crypto Discount), accompanied by a free 15 minute 1:1 evaluation build. The sole compatibility guarantee is that the current release works and is tested with the current World of Tanks Blitz version at the time of purchase; future updates may or may not be provided and may or may not be paid.",
        sections: &[
            LegalSection {
                heading: "1. Acceptance of Terms and Independent Solo Developer Identity",
                paragraphs: &[
                    "These Terms of Service constitute a legally binding agreement between you and the independent solo developer operating CR1M Pro and https://cr1m.net, governing your access to this website, the complimentary 15 minute evaluation software, and the licensed retail edition of CR1M Pro for Microsoft Windows.",
                    "By downloading the evaluation executable, purchasing a license key, or activating CR1M Pro on your computer, you confirm that you are of legal age to form a binding contract in your jurisdiction and accept these Terms of Service, our Privacy Notice, and our Refund Policy in full.",
                ],
            },
            LegalSection {
                heading: "2. Product Description and 1:1 Prepurchase Evaluation Unit",
                paragraphs: &[
                    "CR1M Pro is a standalone desktop optimization utility for Windows 10 and Windows 11 designed to eliminate mouse acceleration, reduce sniper view input delay, and stabilize frame pacing up to 225 FPS for World of Tanks Blitz PC clients including Steam, Wargaming Game Center, and Microsoft Store.",
                    "Prior to purchasing, every user is provided free access to a 15 minute Evaluation Unit (Test Drive build). In formal functional terms, the Evaluation Unit is a strict 1:1 copy of the licensed retail executable containing identical optimization logic, identical input handling, and identical system requirements, differing solely in its 15 minute session timer.",
                ],
            },
            LegalSection {
                heading: "3. License Grant, Single PC Online Seat, and PC Switching",
                paragraphs: &[
                    "Subject to full payment of the applicable one time license price ($12.99 USD standard PayPal & Card checkout, or $9.99 USD via our Instant Direct Crypto Discount) and ongoing compliance with these Terms, CR1M Pro grants you a personal, limited, nonexclusive, nontransferable, and revocable license to install and execute CR1M Pro on one active Windows computer at a time.",
                    "CR1M Pro uses a hardware free local cryptographic installation identity protected by Windows Data Protection (DPAPI) and lightweight online session validation while World of Tanks Blitz is running, so hardware upgrades (such as changing a GPU, CPU, motherboard, or BIOS) do not lock you out. You may switch your license to a different Windows computer an unlimited number of times, subject to a 24 hour cooldown between consecutive PC switches.",
                ],
            },
            LegalSection {
                heading: "4. Prohibited Conduct, Anti Sharing, and Automated Leak Protection",
                paragraphs: &[
                    "You may not copy, redistribute, sublicense, resell, rent, share license keys publicly or privately, bypass licensing checks, spoof session tokens, or reverse engineer, decompile, or disassemble CR1M Pro binaries except to the limited extent expressly permitted by applicable mandatory law.",
                    "To prevent public key leaking while protecting legitimate buyers, CR1M Pro employs automated anti leak protection. If a key is attempted concurrently across many distinct computers and separate internet networks in a short period, transfers to new computers may be temporarily locked while keeping the existing active PC working until verified with support@cr1m.net. Freshly leaked or distributed keys abused across numerous unrelated devices and networks, or any attempt to circumvent seat validation or misrepresent CR1M Pro as an official game publisher product, may result in immediate and permanent license revocation without compensation.",
                ],
            },
            LegalSection {
                heading: "5. Pure User Mode Scope and Fair Play Integrity",
                paragraphs: &[
                    "CR1M Pro operates strictly in standard Windows user mode without kernel drivers and without modifying game installation archives, ballistic calculations, spotting mechanics, or server logic. The utility is engineered solely for input responsiveness and frame pacing.",
                    "You acknowledge that you install and run third party desktop utilities at your own discretion and remain solely responsible for ensuring your software configuration complies with any applicable platform or game publisher end user agreements.",
                ],
            },
            LegalSection {
                heading: "6. Pricing, Current Version Scope, Optional Updates, and Discontinuation",
                paragraphs: &[
                    "The CR1M Pro license is offered at a transparent one time standard price of $12.99 USD via PayPal & Card checkout, or $9.99 USD with our Instant Direct Crypto Discount, with no recurring subscriptions. Payments are processed securely through supported third party payment providers shown at checkout (NOWPayments for direct low fee crypto settlement and PayPal Business for PayPal & Card checkout), with instant on screen and email key delivery upon settlement.",
                    "Your purchase covers solely the current release of CR1M Pro as tested and verified with the current World of Tanks Blitz PC client version available at the time of purchase. Compatibility with the current tested World of Tanks Blitz version at purchase is the sole scope of delivery and sole compatibility assurance provided.",
                    "Because CR1M Pro is developed and maintained strictly by an independent solo developer, future updates, compatibility patches, bug fixes, maintenance, or ongoing support for future World of Tanks Blitz, Wargaming, Steam, Microsoft Store, or Microsoft Windows releases are NOT guaranteed. Future updates may or may not be provided at the developer's sole and absolute discretion, and if ever developed or offered, may or may not be paid as a separate upgrade or license.",
                    "The independent solo developer reserves the absolute and unconditional right at any time, without prior notice, liability, compensation, or refund obligation, to modify, suspend, cease maintaining, or permanently discontinue CR1M Pro, its updates, or its distribution.",
                ],
            },
            LegalSection {
                heading: "7. Strict No Refund Policy",
                paragraphs: &[
                    "All CR1M Pro lifetime license sales are strictly final with no refunds, exchanges, or cancellations once payment is submitted and digital fulfillment is initiated.",
                    "Because the complimentary 15 minute Evaluation Unit is a 1:1 functional copy of the retail product allowing complete verification on your exact Windows hardware beforehand, purchasing constitutes your binding acknowledgment of our Strict No Refund Policy.",
                ],
            },
            LegalSection {
                heading: "8. Disclaimer of Warranties, Limitation of Liability, and Waiver of Discontinuation Claims",
                paragraphs: &[
                    "CR1M Pro and the cr1m.net website are provided strictly on an as is and as available basis without warranties of any kind beyond verified operation of the current release on the current tested World of Tanks Blitz version at the time of purchase. All express, implied, or statutory warranties, including merchantability, fitness for a particular purpose, uninterrupted future compatibility, ongoing maintenance, or indefinite product lifecycle, are expressly disclaimed to the fullest extent permitted by law.",
                    "To the maximum extent permitted by applicable law, you irrevocably waive, release, and agree not to assert any legal action, lawsuit, demand, claim, or proceeding against the independent solo developer or CR1M Pro arising from or relating to the absence or delay of updates, paid future updates, third party game client or operating system breaking changes, or temporary or permanent discontinuation of CR1M Pro.",
                    "In no event shall the solo developer or CR1M Pro be liable for any indirect, incidental, special, consequential, or punitive damages, or for any loss of data, profits, or account access, and total aggregate liability for any nonwaivable claim shall never exceed the exact amount actually paid by you for your license ($9.99 USD or $12.99 USD).",
                ],
            },
            LegalSection {
                heading: "9. Amendments, Severability, and Contact",
                paragraphs: &[
                    "We may update these Terms of Service periodically to reflect technical, legal, or payment infrastructure updates. The latest revision date is displayed at the top of this document, and continued use of the website or software following publication constitutes acceptance of the revised terms. If any provision is held unenforceable, all remaining provisions stay in full effect.",
                    "Questions regarding these Terms of Service or license compliance may be directed to support@cr1m.net.",
                ],
            },
        ],
    },
    privacy: LegalDocument {
        title: "Privacy Notice",
        subtitle: "How CR1M Pro collects, minimizes, safeguards, and limits personal and technical data across cr1m.net and our desktop software.",
        summary_badge: "Privacy First \u{00B7} Minimal Online Validation \u{00B7} Zero Ad Tracking",
        summary_text: "We collect only the bare minimum technical and transactional data required to deliver downloads, verify payments, and validate your single PC license seat using a hardware free cryptographic installation identifier. We never sell personal data and never run advertising trackers.",
        sections: &[
            LegalSection {
                heading: "1. Data Controller and Contact Information",
                paragraphs: &[
                    "This Privacy Notice explains how CR1M Pro, operating https://cr1m.net, processes personal and technical information when you visit our website, download the 15 minute evaluation build, purchase a lifetime license, or activate the CR1M Pro Windows utility.",
                    "For all privacy questions, data access inquiries, or erasure requests, you may contact us directly at support@cr1m.net.",
                ],
            },
            LegalSection {
                heading: "2. Categories of Information We Collect",
                paragraphs: &[
                    "When you purchase a license or contact support, we process limited transactional details including your receipt email address, order identifier, payment status, selected payment currency, payment provider confirmation references, checkout terms acceptance timestamp, and an irreversible SHA256 hash of your IP address for fraud and dispute protection. When you activate a paid CR1M Pro license, our server stores a random hardware free cryptographic installation identifier and public key generated on your Windows installation, plus short lived hashed network prefix anti leak events retained for up to 48 hours. When you run the optional 15 minute Free Test Drive, our server receives only a one way SHA256 cryptographic hash of your hardware identifier and IP hash to track your 15 minute trial balance.",
                    "When you browse cr1m.net, our edge infrastructure (Cloudflare) transiently processes standard HTTP request metadata including your IP address and country code strictly to deliver content, enforce rate limits against abuse, serve automatic initial language detection, and maintain aggregate anonymous download counts.",
                ],
            },
            LegalSection {
                heading: "3. Information We Deliberately Never Collect",
                paragraphs: &[
                    "We never collect, view, or store your credit card numbers, CVV codes, bank credentials, or private cryptocurrency wallet keys; all payment instruments are handled exclusively by external payment processors. Paid license activation does not read or transmit your motherboard, CPU, disk, or GPU serial numbers, and we never store raw trial hardware identifiers in plaintext.",
                    "While playing World of Tanks Blitz with CR1M Pro active, the desktop app sends only lightweight periodic seat validation heartbeats and read only signed update checks to cr1m.net. The desktop utility does not collect gameplay recordings, keystrokes, account credentials, browsing history, or behavioral telemetry, and cr1m.net contains zero third party advertising pixels or behavioral tracking scripts.",
                ],
            },
            LegalSection {
                heading: "4. Purposes and Legal Bases for Processing",
                paragraphs: &[
                    "We process order records, receipt emails, and hardware free cryptographic seat identifiers strictly as necessary to perform our contract with you: fulfilling your digital license key, validating your single active PC session, supporting PC switches, and providing customer support.",
                    "We process transient network security metadata, 48 hour hashed anti leak records, and rate limiting logs under our legitimate interest in protecting cr1m.net and legitimate buyers from automated abuse, key leaks, fraud, and denial of service attacks, and retain transaction records where required to satisfy applicable financial, tax, or dispute resolution obligations.",
                ],
            },
            LegalSection {
                heading: "5. Local Browser Storage and Essential Cookies",
                paragraphs: &[
                    "cr1m.net uses strictly necessary browser localStorage keys solely to remember your manually selected interface language (English, Russian, Ukrainian, or Arabic) and preferred visual theme (Auto, Dark, or Light).",
                    "We do not set advertising cookies, cross site tracking cookies, or social media retargeting beacons. Essential security challenges such as Cloudflare Turnstile, when active during checkout, operate solely to distinguish genuine users from automated bots.",
                ],
            },
            LegalSection {
                heading: "6. Third Party Infrastructure and Payment Processors",
                paragraphs: &[
                    "We share technical or transactional data only with carefully selected infrastructure providers strictly needed to operate the service: Cloudflare Inc. (edge hosting, D1 relational database, R2 software delivery, and DDoS protection), NOWPayments (cryptocurrency settlement), PayPal (PayPal & Card checkout), and Resend and Brevo (transactional license receipt and recovery emails).",
                    "We never sell, rent, or trade your personal information to data brokers, advertisers, or unrelated third parties. Each external payment processor and email provider maintains its own independent privacy policy governing execution.",
                ],
            },
            LegalSection {
                heading: "7. Security Safeguards",
                paragraphs: &[
                    "All communications between your browser, the CR1M Pro application, and cr1m.net are encrypted in transit using modern HTTPS with Strict Transport Security (HSTS). Webhook callbacks are authenticated with cryptographic HMAC signatures, checkout status access is gated by hashed opaque claim tokens, and HTTP responses enforce strict Content Security Policy headers.",
                    "While no internet transmission or electronic storage mechanism can be guaranteed completely invulnerable, we continually apply defense in depth measures to protect license integrity and customer records against unauthorized access or alteration.",
                ],
            },
            LegalSection {
                heading: "8. Data Retention and International Transfers",
                paragraphs: &[
                    "License keys, active cryptographic seat identifiers, and core order fulfillment records are retained for the lifetime of your license so you can keep using CR1M Pro, switch PCs, recover your key, and verify license status at any time. Ephemeral hashed anti leak attempt logs are automatically pruned after 48 hours. Optional support emails are retained only as long as necessary to resolve your inquiry or satisfy legal obligations.",
                    "Because Cloudflare operates a global edge network, technical requests and database records may be processed securely outside your home country subject to standard international data transfer safeguards.",
                ],
            },
            LegalSection {
                heading: "9. Your Privacy Rights and Policy Updates",
                paragraphs: &[
                    "Depending on your jurisdiction (including the European Economic Area, United Kingdom, California, and other regions with data protection laws), you have the right to request access to personal data we hold about you, request correction of inaccurate records, request deletion where no overriding legal or fraud prevention obligation applies, or object to certain processing. To exercise these rights, email support@cr1m.net.",
                    "cr1m.net is not directed to children under the age of 13 (or the higher minimum digital consent age in your country), and we do not knowingly collect data from children. Material updates to this Privacy Notice will be published on this page with an updated effective date.",
                ],
            },
        ],
    },
    refund: LegalDocument {
        title: "Strict No Refund Policy",
        subtitle: "All CR1M Pro lifetime license purchases are strictly final because a free 15 minute 1:1 copy of the retail software is provided for full testing prior to purchase.",
        summary_badge: "All Sales Final \u{00B7} 1:1 Free Test Drive Included",
        summary_text: "No refunds, returns, or exchanges are accepted under any circumstance. Our free 15 minute Test Drive Unit is a 1:1 functional copy of the full retail software so you can verify performance and compatibility on your own PC before committing.",
        sections: &[
            LegalSection {
                heading: "1. All Sales Final and Strict No Refund Rule",
                paragraphs: &[
                    "All purchases of CR1M Pro lifetime licenses ($12.99 USD standard PayPal & Card checkout or $9.99 USD Instant Direct Crypto Discount) are strictly final and nonrefundable. Once payment has been submitted and a digital license key is generated or delivered, we do not offer full refunds, partial refunds, credits, exchanges, or order cancellations under any circumstance.",
                    "This policy applies uniformly across all supported payment methods, currencies, and regions, and forms a mandatory condition of purchasing CR1M Pro.",
                ],
            },
            LegalSection {
                heading: "2. 1:1 Retail Functional Equivalence of the Evaluation Unit",
                paragraphs: &[
                    "To eliminate any uncertainty before purchase, CR1M Pro provides every prospective buyer with free, unrestricted access to a 15 minute Evaluation Unit (Test Drive build) directly on https://cr1m.net with no registration and no payment card required.",
                    "The Evaluation Unit is a strict 1:1 functional copy of the commercial retail unit. It executes the exact same Windows binary, applies the exact same mouse acceleration removal, sniper mode responsiveness fix, and display adaptive up to 225 FPS pacing engine, and exhibits identical system compatibility as the paid licensed edition, differing exclusively in its 15 minute trial timer.",
                ],
            },
            LegalSection {
                heading: "3. Mandatory Prepurchase Testing Responsibility",
                paragraphs: &[
                    "Because you can download and run a 1:1 copy of the retail software directly on your own computer before paying a single cent, it is your sole responsibility to test CR1M Pro on your exact Windows version, hardware configuration, monitor refresh setup, and World of Tanks Blitz client (Steam, WGC, or Microsoft Store) prior to committing to a purchase.",
                    "Claims of hardware incompatibility, insufficient frame rate gain, preference changes, accidental purchase, failure to test the complimentary Evaluation Unit beforehand, subsequent World of Tanks Blitz or Windows updates, absence of future updates, paid future upgrades, or discontinuation of development do not qualify for a refund or legal claim.",
                ],
            },
            LegalSection {
                heading: "4. Instant Digital License Fulfillment",
                paragraphs: &[
                    "Upon payment confirmation, our automated licensing system immediately mints and issues a unique cryptographic CR1M Pro license key ready for instant single PC online seat activation.",
                    "Because intangible digital license keys cannot be physically returned or reliably uncopied once issued, digital delivery is complete and irreversible the moment your key is generated.",
                ],
            },
            LegalSection {
                heading: "5. Unauthorized Chargebacks and Payment Disputes",
                paragraphs: &[
                    "Initiating an unauthorized chargeback, reversal, or fraudulent payment dispute after receiving a valid CR1M Pro license key constitutes a direct breach of our Terms of Service.",
                    "In the event of a dispute, the associated license key is immediately and permanently revoked, and we reserve the right to submit complete transaction records, checkout terms acceptance timestamps, activation logs, and documentation of our 1:1 free Evaluation Unit availability to the payment processor.",
                ],
            },
            LegalSection {
                heading: "6. Prepurchase Questions and Technical Support",
                paragraphs: &[
                    "While refunds are never granted, we stand firmly behind our software. If you encounter any installation error, key delivery delay, or activation question either during your 15 minute Test Drive or after purchasing, contact us at support@cr1m.net with your order identifier and a brief description of the issue.",
                    "We strongly encourage resolving any technical questions with our support team during your free 1:1 Evaluation Unit session before completing a purchase.",
                ],
            },
        ],
    },
    disclaimer: LegalDocument {
        title: "Wargaming Non Affiliation Disclaimer",
        subtitle: "Formal notice of independent development, trademark ownership, and pure Windows user mode operation.",
        summary_badge: "Independent Third Party Utility \u{00B7} Zero Affiliation",
        summary_text: "CR1M Pro is independently created for PC players and is not affiliated with, endorsed by, sponsored by, or officially connected to Wargaming Group Limited.",
        sections: &[
            LegalSection {
                heading: "1. Independent Software and Non Affiliation",
                paragraphs: &[
                    "CR1M Pro is an independent third party Windows optimization utility created for players. CR1M Pro is not affiliated with, endorsed by, sponsored by, authorized by, or officially connected to Wargaming Group Limited, Wargaming.net, World of Tanks, or World of Tanks Blitz.",
                    "No partnership, endorsement, certification, or official relationship exists between CR1M Pro and any game publisher, studio, or digital storefront mentioned on this website.",
                ],
            },
            LegalSection {
                heading: "2. Ownership of Trademarks and Compatibility Reference",
                paragraphs: &[
                    "All product names, game titles, client names (including Steam, Wargaming Game Center, and Microsoft Store), logos, and registered trademarks referenced on https://cr1m.net remain the exclusive property of their respective owners.",
                    "Any reference to third party names or titles is provided strictly for descriptive compatibility identification so users understand which PC environments CR1M Pro is designed to work alongside.",
                ],
            },
            LegalSection {
                heading: "3. Pure User Mode Operation and Fair Play Commitment",
                paragraphs: &[
                    "CR1M Pro operates strictly in standard Windows user mode solely to address mouse acceleration, sniper zoom input delay, and frame pacing stability. It does not alter game archives, gameplay balance, spotting mechanics, or server communication.",
                    "Users remain independently responsible for complying with all applicable game terms of service whenever installing or running third party PC software.",
                ],
            },
        ],
    },
};

static LEGAL_RU: LegalBundle = LegalBundle {
    effective_date: "30 декабря 2026",
    license_rules: &[
        "1 активный ПК с Windows одновременно, защита локальным Windows DPAPI без привязки к железу (замена видеокарты, процессора, платы или BIOS не блокирует ключ).",
        "Неограниченное количество переносов между ПК с паузой 24 часа между последовательными переносами.",
        "Без регистрации и почты внутри CR1M Pro: просто вставьте ключ один раз при подключении к сети и играйте.",
        "Защита от утечек бережёт добросовестных владельцев и блокирует слитые ключи. Помощь: support@cr1m.net.",
    ],
    terms: LegalDocument {
        title: "Условия использования",
        subtitle: "Правила использования сайта cr1m.net, бесплатной 15 минутной тестовой сборки и всех лицензий программы CR1M Pro.",
        summary_badge: "Пожизненная лицензия на 1 ПК \u{00B7} Строго без возвратов",
        summary_text: "CR1M Pro создаётся и поддерживается одним независимым разработчиком как персональная утилита для Windows (стандартная цена $12.99 USD через PayPal и карту, либо $9.99 USD с прямой криптоскидкой) с бесплатной 15 минутной копией 1:1 до покупки. Единственной гарантией является работа текущей протестированной сборки с текущей версией World of Tanks Blitz на момент покупки; будущие обновления могут предоставляться или не предоставляться и могут быть платными или бесплатными.",
        sections: &[
            LegalSection {
                heading: "1. Принятие условий и статус независимого разработчика",
                paragraphs: &[
                    "Настоящие Условия использования представляют собой юридически обязательное соглашение между вами и независимым индивидуальным разработчиком, управляющим CR1M Pro и сайтом https://cr1m.net, регулирующее доступ к сайту, бесплатной 15 минутной тестовой сборке и лицензированной версии CR1M Pro для Microsoft Windows.",
                    "Скачивая тестовый исполняемый файл, приобретая лицензионный ключ или активируя CR1M Pro на своём компьютере, вы подтверждаете достижение совершеннолетия в вашей юрисдикции и полное согласие с настоящими Условиями использования, Уведомлением о конфиденциальности и Политикой возвратов.",
                ],
            },
            LegalSection {
                heading: "2. Описание продукта и тестовый экземпляр 1:1 перед покупкой",
                paragraphs: &[
                    "CR1M Pro является самостоятельной настольной утилитой оптимизации для Windows 10 и Windows 11, предназначенной для устранения акселерации мыши, снижения задержки снайперского режима и стабилизации ритма кадров до 225 FPS в ПК клиентах World of Tanks Blitz, включая Steam, Wargaming Game Center и Microsoft Store.",
                    "До совершения покупки каждому пользователю предоставляется бесплатный доступ к 15 минутному тестовому экземпляру. С юридической и технической точки зрения тестовый экземпляр является точной функциональной копией 1:1 розничной лицензионной программы, содержащей идентичный исполняемый код, идентичные алгоритмы оптимизации и системные требования, отличаясь исключительно 15 минутным таймером ознакомления.",
                ],
            },
            LegalSection {
                heading: "3. Предоставление лицензии, онлайн слот на один ПК и перенос",
                paragraphs: &[
                    "При условии полной оплаты разового лицензионного сбора ($12.99 USD стандартной оплатой через PayPal и карту либо $9.99 USD со скидкой при прямой криптооплате) и соблюдения настоящих Условий CR1M Pro предоставляет вам персональную, ограниченную, неисключительную, непередаваемую и отзывную лицензию на установку и запуск CR1M Pro на одном активном компьютере Windows одновременно.",
                    "CR1M Pro использует локальный криптографический идентификатор установки без привязки к оборудованию, защищённый Windows Data Protection (DPAPI), и лёгкую онлайн проверку сессии во время работы World of Tanks Blitz, поэтому обновление комплектующих (видеокарты, процессора, материнской платы или BIOS) не блокирует лицензию. Вы можете переносить ключ на другой ПК с Windows неограниченное число раз с обязательной паузой 24 часа между последовательными переносами.",
                ],
            },
            LegalSection {
                heading: "4. Запрещённые действия, защита от передачи и утечек ключей",
                paragraphs: &[
                    "Запрещается копировать, распространять, сублицензировать, перепродавать, сдавать в аренду, передавать ключи третьим лицам публично или приватно, обходить механизмы лицензирования, подделывать токены сессии, а также декомпилировать, дизассемблировать или осуществлять обратную разработку бинарных файлов CR1M Pro сверх пределов, прямо разрешённых императивным законом.",
                    "Для предотвращения массовой утечки ключей без ущерба для добросовестных покупателей CR1M Pro использует автоматическую защиту от утечек. При одновременных попытках запуска ключа с множества разных компьютеров и независимых сетей за короткое время переносы на новые ПК могут быть временно заблокированы с сохранением работы на текущем активном ПК до проверки через support@cr1m.net. Свежевыложенные в сеть ключи, массово используемые с десятков посторонних устройств и сетей, а также любые попытки обхода проверки сессии или выдачи CR1M Pro за официальный продукт издателя игры влекут немедленный и безвозвратный отзыв лицензии без компенсации.",
                ],
            },
            LegalSection {
                heading: "5. Работа в чистом user mode и честная игра",
                paragraphs: &[
                    "CR1M Pro работает исключительно в стандартном пользовательском режиме Windows без драйверов ядра и не изменяет игровые архивы, баллистику, механику засвета или серверную логику. Утилита создана исключительно для плавности ввода и стабильного ритма кадров.",
                    "Вы подтверждаете, что устанавливаете и используете сторонние утилиты Windows по собственному усмотрению и самостоятельно несёте ответственность за соблюдение пользовательских соглашений соответствующих игровых платформ и издателей.",
                ],
            },
            LegalSection {
                heading: "6. Стоимость, объём текущей версии, необязательные обновления и прекращение поддержки",
                paragraphs: &[
                    "Лицензия CR1M Pro предлагается по прозрачной разовой стандартной цене $12.99 USD через PayPal и карту, либо за $9.99 USD с мгновенной прямой криптоскидкой, без подписок. Оплата обрабатывается через поддерживаемых сторонних платёжных провайдеров (NOWPayments и PayPal Business) с мгновенной выдачей ключа на экране и по почте.",
                    "Ваша покупка распространяется исключительно на текущий выпуск CR1M Pro, протестированный и подтверждённый для работы с актуальной версией ПК клиента World of Tanks Blitz на момент приобретения. Работа текущей проверенной сборки с текущей версией World of Tanks Blitz является единственным объёмом поставки и единственной гарантией совместимости.",
                    "Поскольку CR1M Pro разрабатывается и поддерживается исключительно одним независимым разработчиком, выпуск будущих обновлений, патчей совместимости, исправлений ошибок или дальнейшая поддержка будущих версий World of Tanks Blitz, Wargaming, Steam, Microsoft Store или Microsoft Windows НЕ гарантируются. Будущие обновления могут предоставляться либо не предоставляться по исключительному усмотрению разработчика, а в случае выпуска могут быть как бесплатными, так и платными в виде отдельного обновления или лицензии.",
                    "Независимый разработчик оставляет за собой безусловное право в любой момент, без предварительного уведомления, ответственности, компенсации или обязанности возврата средств изменять, приостанавливать, прекращать поддержку или полностью прекращать разработку и распространение CR1M Pro.",
                ],
            },
            LegalSection {
                heading: "7. Строгая политика без возвратов",
                paragraphs: &[
                    "Все продажи пожизненной лицензии CR1M Pro являются строго окончательными: возвраты средств, обмены и отмены заказов после отправки платежа и запуска цифровой выдачи ключа не осуществляются.",
                    "Поскольку бесплатный 15 минутный тестовый экземпляр является точной функциональной копией 1:1 розничного продукта и позволяет полностью проверить работу на вашем ПК заранее, оформление покупки означает ваше обязательное согласие со строгой политикой без возвратов.",
                ],
            },
            LegalSection {
                heading: "8. Отказ от гарантий, ограничение ответственности и отказ от претензий при прекращении обновлений",
                paragraphs: &[
                    "Программа CR1M Pro и сайт cr1m.net предоставляются строго на условиях как есть и по мере доступности без каких либо иных гарантий помимо проверенной работы текущего выпуска с актуальной версией World of Tanks Blitz на момент покупки. Все явные, подразумеваемые и законные гарантии, включая товарную пригодность, соответствие конкретным целям, постоянную будущую совместимость или бессрочное сопровождение, прямо исключаются в максимальной степени, допускаемой законом.",
                    "В максимальной степени, разрешённой применимым правом, вы безотзывно отказываетесь от предъявления любых судебных исков, требований, претензий и юридических разбирательств против независимого разработчика или CR1M Pro в связи с отсутствием или задержкой обновлений, выпуском платных обновлений, изменениями стороннего игрового клиента или ОС либо временным или полным прекращением разработки и распространения CR1M Pro.",
                    "Ни при каких обстоятельствах разработчик или CR1M Pro не несут ответственности за косвенные, случайные, штрафные или последующие убытки, потерю данных, упущенную выгоду или доступ к аккаунтам, а совокупная ответственность по любым неисключаемым требованиям никогда не превышает фактически уплаченную вами сумму ($9.99 USD или $12.99 USD).",
                ],
            },
            LegalSection {
                heading: "9. Изменения условий, делимость и контакты",
                paragraphs: &[
                    "Мы можем периодически обновлять настоящие Условия использования при изменении технических, правовых или платёжных требований. Дата последней редакции указывается в верхней части документа, а дальнейшее использование сайта или программы означает принятие обновлённых условий. Недействительность отдельного пункта не влияет на силу остальных положений.",
                    "Вопросы по настоящим Условиям использования или соблюдению лицензии направляйте на адрес support@cr1m.net.",
                ],
            },
        ],
    },
    privacy: LegalDocument {
        title: "Уведомление о конфиденциальности",
        subtitle: "Как CR1M Pro собирает, минимизирует и защищает персональные и технические данные на сайте cr1m.net и в приложении.",
        summary_badge: "Минимум данных \u{00B7} Лёгкая онлайн проверка \u{00B7} Без рекламы и трекеров",
        summary_text: "Мы обрабатываем лишь минимальный объём данных, необходимый для выдачи загрузок, подтверждения оплаты и проверки онлайн слота на 1 ПК с помощью случайного криптографического идентификатора установки без привязки к железу. Мы никогда не продаём данные и не используем рекламные трекеры.",
        sections: &[
            LegalSection {
                heading: "1. Оператор данных и контактная информация",
                paragraphs: &[
                    "Настоящее Уведомление о конфиденциальности разъясняет, как CR1M Pro, оператор сайта https://cr1m.net, обрабатывает персональную и техническую информацию при посещении сайта, загрузке 15 минутной тестовой сборки, покупке пожизненной лицензии и активации утилиты CR1M Pro.",
                    "По всем вопросам конфиденциальности, доступа к данным или их удаления вы можете связаться с нами напрямую по адресу support@cr1m.net.",
                ],
            },
            LegalSection {
                heading: "2. Категории собираемых данных",
                paragraphs: &[
                    "При покупке лицензии или обращении в поддержку мы обрабатываем ограниченные транзакционные сведения: адрес электронной почты для доставки ключа, идентификатор заказа, статус оплаты, выбранную валюту, референсы подтверждения от платёжного провайдера, отметку времени принятия условий и необратимый хеш SHA256 вашего IP адреса для защиты от мошенничества и споров. При активации платной лицензии CR1M Pro сервер хранит случайный криптографический идентификатор установки без привязки к оборудованию и открытый ключ, созданные на вашей установке Windows, а также краткосрочные хешированные события подсети для защиты от утечек, удаляемые через 48 часов. При запуске бесплатного 15 минутного теста сервер получает только односторонний хеш SHA256 идентификатора оборудования и хеш IP для учёта 15 минутного баланса теста.",
                    "При посещении cr1m.net пограничная инфраструктура Cloudflare временно обрабатывает стандартные метаданные HTTP запросов, включая IP адрес и код страны, исключительно для доставки сайта, защиты от злоупотреблений, первичного определения языка интерфейса и анонимного подсчёта загрузок.",
                ],
            },
            LegalSection {
                heading: "3. Данные, которые мы принципиально не собираем",
                paragraphs: &[
                    "Мы никогда не собираем, не просматриваем и не храним номера банковских карт, коды CVV, банковские реквизиты или приватные ключи криптокошельков: обработка платёжных реквизитов полностью выполняется внешними платёжными провайдерами. Платная активация лицензии не считывает и не передаёт серийные номера материнской платы, процессора, дисков или видеокарты, а исходные аппаратные идентификаторы теста никогда не хранятся в открытом виде.",
                    "Во время игры в World of Tanks Blitz с активным CR1M Pro приложение отправляет на cr1m.net только лёгкие периодические сигналы подтверждения сессии и проверки подписанных обновлений. Приложение не собирает записи экрана, нажатия клавиш, игровые пароли, историю браузера или поведенческую телеметрию, а сайт cr1m.net не содержит рекламных пикселей и сторонних скриптов отслеживания.",
                ],
            },
            LegalSection {
                heading: "4. Цели и правовые основания обработки",
                paragraphs: &[
                    "Мы обрабатываем записи о заказах, почту для чека и криптографические идентификаторы установки без привязки к железу строго в рамках исполнения договора с вами: для выдачи лицензионного ключа, подтверждения активной сессии на одном ПК, переноса между ПК и оказания технической поддержки.",
                    "Временные сетевые метаданные безопасности, 48 часовые хешированные события защиты от утечек и журналы ограничения частоты запросов обрабатываются на основании законного интереса по защите cr1m.net и добросовестных покупателей от автоматических атак, утечек ключей и мошенничества, а сведения о транзакциях сохраняются в объёме, требуемом финансовыми и спорными процедурами.",
                ],
            },
            LegalSection {
                heading: "5. Локальное хранилище браузера и технические cookie",
                paragraphs: &[
                    "Сайт cr1m.net использует строго необходимые ключи localStorage браузера исключительно для сохранения выбранного вами языка интерфейса (английский, русский, украинский или арабский) и темы оформления (Авто, Тёмная или Светлая).",
                    "Мы не устанавливаем рекламные cookie, межсайтовые трекеры или маяки ретаргетинга. Технические проверки безопасности, такие как Cloudflare Turnstile при оплате, служат исключительно для защиты от автоматических ботов.",
                ],
            },
            LegalSection {
                heading: "6. Сторонняя инфраструктура и платёжные провайдеры",
                paragraphs: &[
                    "Мы передаём технические или платёжные сведения только проверенным поставщикам инфраструктуры, без которых работа сервиса невозможна: Cloudflare Inc. (хостинг на границе сети, база данных D1, хранилище файлов R2 и защита от DDoS), NOWPayments (криптовалютные расчёты), PayPal (оплата через PayPal и банковскую карту), а также Resend и Brevo (транзакционная доставка писем с ключами и восстановлением).",
                    "Мы никогда не продаём, не сдаём в аренду и не передаём ваши персональные данные брокерам данных, рекламным сетям или посторонним лицам. Каждый внешний платёжный и почтовый провайдер руководствуется собственной политикой конфиденциальности.",
                ],
            },
            LegalSection {
                heading: "7. Меры защиты информации",
                paragraphs: &[
                    "Все соединения между вашим браузером, приложением CR1M Pro и сайтом cr1m.net шифруются при передаче по современному протоколу HTTPS с политикой HSTS. Вебхуки оплаты проверяются криптографическими подписями HMAC, статус заказа защищён хешированными токенами доступа, а ответы сервера применяют строгие заголовки Content Security Policy.",
                    "Хотя ни один способ передачи данных в сети не может гарантировать абсолютную неуязвимость, мы последовательно применяем многоуровневую защиту для сохранности лицензий и данных клиентов.",
                ],
            },
            LegalSection {
                heading: "8. Сроки хранения и трансграничная передача",
                paragraphs: &[
                    "Лицензионные ключи, активные криптографические идентификаторы сессии и базовые записи о заказах хранятся в течение всего срока действия пожизненной лицензии, чтобы вы могли пользоваться CR1M Pro, переносить ключ на другой ПК, восстанавливать ключ и проверять его статус в любое время. Временные хешированные события защиты от утечек автоматически удаляются через 48 часов. Необязательные обращения по почте хранятся ровно столько, сколько нужно для решения запроса и соблюдения правовых требований.",
                    "Поскольку Cloudflare использует глобальную распределённую сеть, технические запросы и записи базы данных могут безопасно обрабатываться за пределами вашей страны с соблюдением стандартных гарантий защиты данных.",
                ],
            },
            LegalSection {
                heading: "9. Ваши права и обновления уведомления",
                paragraphs: &[
                    "В зависимости от вашей юрисдикции (включая ЕЭЗ, Великобританию, Калифорнию и иные регионы с законами о защите данных) вы вправе запросить доступ к вашим персональным данным, их исправление, удаление при отсутствии преобладающих законных оснований хранения или ограничение обработки. Для реализации прав напишите на support@cr1m.net.",
                    "Сайт cr1m.net не предназначен для детей младше 13 лет (или более высокого возраста цифрового согласия в вашей стране), и мы сознательно не собираем данные детей. Существенные изменения данного Уведомления публикуются на этой странице с обновлённой датой.",
                ],
            },
        ],
    },
    refund: LegalDocument {
        title: "Строгая политика без возвратов",
        subtitle: "Все покупки пожизненной лицензии CR1M Pro окончательны, поскольку перед оплатой предоставляется бесплатная 15 минутная копия 1:1 розничной программы.",
        summary_badge: "Все продажи окончательны \u{00B7} Бесплатный тест 1:1 до покупки",
        summary_text: "Возвраты средств, обмены и отмены платежей не производятся ни при каких обстоятельствах. Бесплатный 15 минутный тестовый экземпляр является точной функциональной копией 1:1 розничной версии, позволяя проверить всё на своём ПК до оплаты.",
        sections: &[
            LegalSection {
                heading: "1. Окончательность всех продаж и запрет возвратов",
                paragraphs: &[
                    "Все покупки пожизненной лицензии CR1M Pro ($12.99 USD стандартной оплатой через PayPal и карту либо $9.99 USD со скидкой прямой криптооплаты) являются строго окончательными и не подлежат возврату. После отправки оплаты и генерации либо выдачи цифрового лицензионного ключа мы не предоставляем полные или частичные возвраты средств, кредиты, обмены или отмены заказа ни при каких обстоятельствах.",
                    "Данная политика действует единообразно для всех поддерживаемых способов оплаты, валют и регионов и является обязательным условием приобретения CR1M Pro.",
                ],
            },
            LegalSection {
                heading: "2. Функциональное соответствие 1:1 бесплатного тестового экземпляра розничной версии",
                paragraphs: &[
                    "Чтобы полностью исключить сомнения до оплаты, CR1M Pro предоставляет каждому потенциальному покупателю бесплатный открытый доступ к 15 минутному тестовому экземпляру напрямую на https://cr1m.net без регистрации и без привязки платёжной карты.",
                    "Тестовый экземпляр представляет собой строгую функциональную копию 1:1 коммерческой розничной версии. Он запускает тот же самый исполняемый файл Windows, применяет то же устранение акселерации мыши, фикс задержки снайперского режима и адаптивный движок ритма кадров до 225 FPS, а также имеет идентичную системную совместимость с платной версией, отличаясь исключительно 15 минутным таймером тестирования.",
                ],
            },
            LegalSection {
                heading: "3. Обязательная проверка совместимости до покупки",
                paragraphs: &[
                    "Поскольку вы можете скачать и запустить точную копию 1:1 розничного продукта прямо на своём компьютере до уплаты единого цента, вы несёте полную ответственность за предварительную проверку работы CR1M Pro на вашей версии Windows, конфигурации оборудования, частоте обновления монитора и клиенте World of Tanks Blitz (Steam, WGC или Microsoft Store).",
                    "Заявления о несовместимости оборудования, недостаточном приросте плавности, изменении предпочтений, случайной покупке, пропуске бесплатного тестирования, последующих обновлениях World of Tanks Blitz или Windows, отсутствии будущих обновлений, платных обновлениях либо прекращении разработки не являются основанием для возврата средств или претензий.",
                ],
            },
            LegalSection {
                heading: "4. Мгновенная цифровая выдача лицензионного ключа",
                paragraphs: &[
                    "Сразу после подтверждения оплаты наша автоматическая система лицензирования создаёт и выдаёт уникальный криптографический ключ CR1M Pro, готовый к мгновенной онлайн активации на одном ПК.",
                    "Поскольку нематериальный цифровой лицензионный ключ невозможно физически вернуть или гарантированно удалить у получателя после выдачи, цифровая поставка считается полностью завершённой и необратимой в момент генерации ключа.",
                ],
            },
            LegalSection {
                heading: "5. Несанкционированные чарджбэки и платёжные споры",
                paragraphs: &[
                    "Инициирование необоснованного чарджбэка, отзыва платежа или ложного платёжного спора после получения действующего лицензионного ключа CR1M Pro является прямым нарушением наших Условий использования.",
                    "При открытии спора соответствующий ключ немедленно и навсегда аннулируется, а мы оставляем за собой право передать платёжному провайдеру полные данные транзакции, отметки времени принятия условий при оформлении, журналы активации и подтверждение доступности бесплатной копии 1:1 до покупки.",
                ],
            },
            LegalSection {
                heading: "6. Вопросы перед покупкой и техническая поддержка",
                paragraphs: &[
                    "Несмотря на отсутствие возвратов, мы полностью поддерживаем наш продукт. Если у вас возникла ошибка установки, задержка получения ключа или вопрос по активации во время 15 минутного теста либо после покупки, напишите на support@cr1m.net с указанием идентификатора заказа и кратким описанием ситуации.",
                    "Мы настоятельно рекомендуем решить любые технические вопросы со службой поддержки во время бесплатной сессии с копией 1:1 до завершения оплаты.",
                ],
            },
        ],
    },
    disclaimer: LegalDocument {
        title: "Заявление о независимости от Wargaming",
        subtitle: "Официальное уведомление о независимой разработке, правах на товарные знаки и работе строго в пользовательском режиме Windows.",
        summary_badge: "Независимая сторонняя утилита \u{00B7} Без аффилиации",
        summary_text: "CR1M Pro создана независимо для игроков на ПК и никак не связана, не одобрена, не спонсируется и не аффилирована с Wargaming Group Limited.",
        sections: &[
            LegalSection {
                heading: "1. Независимая утилита и отсутствие аффилиации",
                paragraphs: &[
                    "CR1M Pro является независимой сторонней утилитой оптимизации Windows, созданной для игроков. Проект никак не связан, не аффилирован, не одобрен, не авторизован и не спонсируется Wargaming Group Limited, Wargaming.net, World of Tanks или World of Tanks Blitz.",
                    "Между CR1M Pro и любым издателем игр, студией разработки или цифровой площадкой, упомянутыми на данном сайте, не существует партнёрских, сертификационных или официальных отношений.",
                ],
            },
            LegalSection {
                heading: "2. Товарные знаки и указание совместимости",
                paragraphs: &[
                    "Все названия продуктов, игр, клиентов (включая Steam, Wargaming Game Center и Microsoft Store), логотипы и зарегистрированные товарные знаки, упомянутые на https://cr1m.net, остаются исключительной собственностью их законных правообладателей.",
                    "Любое упоминание сторонних названий приводится исключительно для описательного указания совместимости, чтобы пользователи понимали, с какими ПК средами рассчитана работа CR1M Pro.",
                ],
            },
            LegalSection {
                heading: "3. Работа в пользовательском режиме и принципы честной игры",
                paragraphs: &[
                    "CR1M Pro работает исключительно в стандартном пользовательском режиме Windows только для устранения акселерации мыши, задержки прицела и нестабильного ритма кадров. Программа не модифицирует игровые архивы, баланс, засвет или сетевой обмен с сервером.",
                    "Пользователи самостоятельно отвечают за соблюдение применимых правил игровых сервисов при установке и запуске стороннего программного обеспечения на ПК.",
                ],
            },
        ],
    },
};

static LEGAL_AR: LegalBundle = LegalBundle {
    effective_date: "30 ديسمبر 2026",
    license_rules: &[
        "جهاز Windows نشط واحد في كل مرة، محمي محلياً عبر Windows DPAPI دون قفل عتاد (تحديثات كرت الشاشة أو المعالج أو اللوحة الأم أو BIOS لا تعطل ترخيصك أبداً).",
        "عدد غير محدود من عمليات النقل بين الأجهزة مدى الحياة مع مهلة انتظار 24 ساعة بين كل تبديل جهاز وآخر.",
        "دون تسجيل حساب أو إدخال بريد إلكتروني داخل CR1M Pro: الصق مفتاحك مرة واحدة أثناء الاتصال بالإنترنت والعب.",
        "الحماية الذكية من التسريب تحمي المشترين الشرعيين وتمنع المفاتيح المسرّبة. للدعم: support@cr1m.net.",
    ],
    terms: LegalDocument {
        title: "شروط الخدمة",
        subtitle: "تنظّم استخدام موقع cr1m.net والنسخة التجريبية المجانية لمدة 15 دقيقة وجميع تراخيص برنامج CR1M Pro لنظام Windows.",
        summary_badge: "ترخيص دائم لجهاز واحد \u{00B7} جميع المبيعات نهائية",
        summary_text: "يُطوّر ويُدار CR1M Pro بواسطة مطوّر مستقل واحد كأداة تحسين شخصية لجهاز Windows واحد (بالسعر القياسي \u{200E}$12.99 USD\u{200E} عبر PayPal والبطاقة، أو \u{200E}$9.99 USD\u{200E} عبر خصم العملات الرقمية المباشر) مع وحدة تجربة مجانية مطابقة 1:1 قبل الشراء. الضمان الوحيد هو عمل الإصدار الحالي المختبر مع إصدار World of Tanks Blitz الحالي وقت الشراء، وقد تُوفَّر التحديثات المستقبلية أو لا تُوفَّر وقد تكون مدفوعة أو مجانية.",
        sections: &[
            LegalSection {
                heading: "1. قبول الشروط وهوية المطوّر المستقل",
                paragraphs: &[
                    "تشكّل شروط الخدمة هذه اتفاقية ملزمة قانوناً بينك وبين المطوّر الفردي المستقل المشغّل لبرنامج CR1M Pro والموقع الإلكتروني https://cr1m.net، وتحكم وصولك إلى هذا الموقع والنسخة التجريبية المجانية لمدة 15 دقيقة والإصدار التجاري المرخّص من برنامج CR1M Pro لنظام Microsoft Windows.",
                    "من خلال تحميل الملف التجريبي أو شراء مفتاح ترخيص أو تفعيل CR1M Pro على جهازك، فإنك تقر ببلوغك السن القانونية لإبرام العقود في بلدك وتوافق بشكل كامل على شروط الخدمة هذه وإشعار الخصوصية وسياسة عدم الاسترداد.",
                ],
            },
            LegalSection {
                heading: "2. وصف المنتج ووحدة التجربة المطابقة بنسبة 1:1 قبل الشراء",
                paragraphs: &[
                    "CR1M Pro أداة تحسين مستقلة لنظامي Windows 10 و Windows 11، صُمّمت لإزالة تسارع الماوس وتقليل تأخر استجابة وضع القناص وتثبيت انتظام الإطارات حتى 225 FPS في نسخ World of Tanks Blitz للكمبيوتر، بما في ذلك Steam و Wargaming Game Center و Microsoft Store.",
                    "قبل الالتزام بالشراء، يُتاح لكل مستخدم الوصول المجاني إلى وحدة التجربة لمدة 15 دقيقة. ومن الناحية الوظيفية والقانونية، تُعد وحدة التجربة نسخة مطابقة تماماً بنسبة 1:1 للنسخة التجارية الكاملة، إذ تتضمن نفس الملف التنفيذي ونفس خوارزميات التحسين ونفس متطلبات النظام دون أي انتقاص، ويقتصر الفارق الوحيد على مؤقت التجربة البالغ 15 دقيقة.",
                ],
            },
            LegalSection {
                heading: "3. منح الترخيص والمقعد المتصل لجهاز واحد ونقل الجهاز",
                paragraphs: &[
                    "رهناً بسداد رسوم الترخيص لمرة واحدة (\u{200E}$12.99 USD\u{200E} بالسعر القياسي عبر PayPal والبطاقة أو \u{200E}$9.99 USD\u{200E} عبر خصم الدفع المباشر بالعملات الرقمية) والالتزام الدائم بهذه الشروط، تمنحك CR1M Pro ترخيصاً شخصياً محدوداً غير حصري وغير قابل للتحويل وقابلاً للإلغاء لتثبيت وتشغيل CR1M Pro على جهاز كمبيوتر Windows نشط واحد في كل مرة.",
                    "يستخدم CR1M Pro هوية تثبيت تشفيرية محلية خالية من قفل العتاد محمية عبر Windows Data Protection (DPAPI) مع تحقق خفيف للجلسة عبر الإنترنت أثناء تشغيل World of Tanks Blitz، بحيث لا تؤدي ترقيات العتاد (مثل تبديل كرت الشاشة أو المعالج أو اللوحة الأم أو BIOS) إلى تعطيل ترخيصك. يمكنك نقل ترخيصك إلى جهاز Windows آخر عدداً غير محدود من المرات مع مهلة انتظار 24 ساعة بين كل تبديل جهاز وآخر.",
                ],
            },
            LegalSection {
                heading: "4. الاستخدامات المحظورة ومنع المشاركة والحماية الآلية من التسريب",
                paragraphs: &[
                    "يُحظر عليك نسخ أو إعادة توزيع أو ترخيص من الباطن أو إعادة بيع أو تأجير أو مشاركة مفاتيح الترخيص علناً أو سراً، أو تجاوز آليات التحقق من الترخيص، أو تزييف رموز الجلسات، أو عكس هندسة ملفات CR1M Pro أو تفكيكها إلا ضمن الحدود الضيقة التي يفرضها القانون الإلزامي.",
                    "لمنع تسريب المفاتيح علناً مع حماية المشترين الشرعيين، يطبّق CR1M Pro حماية آلية ضد التسريب. إذا جرت محاولات متزامنة لاستخدام مفتاح عبر عدد كبير من الأجهزة المختلفة والشبكات المستقلة خلال فترة قصيرة، قد تُقفل عمليات النقل لأجهزة جديدة مؤقتاً مع إبقاء الجهاز النشط الحالي يعمل بشكل طبيعي حتى التحقق عبر support@cr1m.net. أما المفاتيح المسرّبة حديثاً والمستخدمة جماعياً عبر أجهزة وشبكات غير مرتبطة، أو أي محاولة للتحايل على التحقق من المقعد أو تقديم CR1M Pro بوصفه منتجاً رسمياً لناشر اللعبة، فتؤدي إلى إلغاء الترخيص فوراً ونهائياً دون أي تعويض.",
                ],
            },
            LegalSection {
                heading: "5. نطاق وضع المستخدم النقي ونزاهة اللعب",
                paragraphs: &[
                    "يعمل CR1M Pro حصرياً داخل وضع المستخدم القياسي في Windows دون أي برامج تشغيل على مستوى النواة ودون تعديل ملفات اللعبة أو حسابات البالستيات أو ميكانيكيات الكشف أو منطق الخادم. صُمّمت الأداة فقط لتحسين استجابة الإدخال وانتظام الإطارات.",
                    "تقرّ بأنك تثبّت وتشغّل أدوات الطرف الثالث على جهازك بمحض إرادتك وتتحمّل وحدك مسؤولية التأكد من توافق إعدادات جهازك مع اتفاقيات الاستخدام الخاصة بأي منصة أو ناشر ألعاب.",
                ],
            },
            LegalSection {
                heading: "6. التسعير ونطاق الإصدار الحالي والتحديثات الاختيارية وإيقاف التطوير",
                paragraphs: &[
                    "يُعرض ترخيص CR1M Pro بسعر قياسي شفاف لمرة واحدة قدره \u{200E}$12.99 USD\u{200E} عبر PayPal والبطاقة، أو \u{200E}$9.99 USD\u{200E} عبر خصم الدفع المباشر بالعملات الرقمية دون اشتراكات متكررة. تُعالج المدفوعات بأمان عبر مزودي الدفع الخارجيين (NOWPayments و PayPal Business) مع تسليم المفتاح فوراً على الشاشة وبالبريد الإلكتروني.",
                    "تغطي عملية الشراء حصراً الإصدار الحالي من CR1M Pro كما تم اختباره والتحقق من عمله مع إصدار World of Tanks Blitz الحالي للكمبيوتر المتاح وقت الشراء. ويُعد توافق الإصدار الحالي المختبر مع إصدار World of Tanks Blitz الحالي وقت الشراء النطاق الوحيد للتسليم والضمان الوحيد للتوافق.",
                    "نظراً لأن CR1M Pro يُطوّر ويُدار بالكامل بواسطة مطوّر فردي مستقل واحد، فإن أي تحديثات مستقبلية أو تصحيحات توافق أو صيانة أو دعم مستمر لإصدارات World of Tanks Blitz أو Wargaming أو Steam أو Microsoft Store أو Microsoft Windows اللاحقة غير مضمونة على الإطلاق. قد تُوفَّر التحديثات المستقبلية أو لا تُوفَّر وفق التقدير المطلق للمطوّر، وإذا تم تطويرها أو طرحها يوماً ما فقد تكون مجانية أو مدفوعة كترقية أو ترخيص منفصل.",
                    "يحتفظ المطوّر المستقل بالحق المطلق وغير المشروط في أي وقت، ودون إشعار مسبق أو مسؤولية قانونية أو تعويض أو التزام بالاسترداد، في تعديل أو تعليق أو إيقاف صيانة أو الإيقاف النهائي لتطوير CR1M Pro أو تحديثاته أو توزيعه.",
                ],
            },
            LegalSection {
                heading: "7. سياسة عدم الاسترداد الصارمة",
                paragraphs: &[
                    "جميع مبيعات ترخيص CR1M Pro الدائم نهائية تماماً ولا تقبل أي استرداد مالي أو استبدال أو إلغاء فور إرسال الدفع وبدء التسليم الرقمي للمفتاح.",
                    "نظراً لأن وحدة التجربة المجانية لمدة 15 دقيقة تمثّل نسخة مطابقة بنسبة 1:1 للوحدة التجارية وتتيح التحقق الكامل على جهازك قبل الدفع، فإن إتمامك لعملية الشراء يُعد إقراراً ملزماً بموافقتك على سياسة عدم الاسترداد الصارمة.",
                ],
            },
            LegalSection {
                heading: "8. إخلاء المسؤولية عن الضمانات وتحديد المسؤولية والتنازل عن مطالبات إيقاف التحديثات",
                paragraphs: &[
                    "يُقدّم برنامج CR1M Pro وموقع cr1m.net حصراً كما هما وحسب التوفر دون أي ضمانات تتجاوز التشغيل المختبر للإصدار الحالي مع إصدار World of Tanks Blitz الحالي وقت الشراء. وتُستبعد صراحةً جميع الضمانات الصريحة أو الضمنية أو القانونية، بما في ذلك الصلاحية التجارية أو الملاءمة لغرض معيّن أو التوافق المستقبلي المستمر أو استمرار الصيانة، إلى أقصى حد يسمح به القانون.",
                    "إلى أقصى حد يسمح به القانون المعمول به، فإنك تتنازل بشكل نهائي وغير قابل للرجوع وتبرئ ذمة المطوّر المستقل و CR1M Pro وتتعهد بعدم رفع أي دعوى قضائية أو إجراء قانوني أو مطالبة أو طلب تعويض ينشأ عن غياب التحديثات أو تأخرها أو طرح تحديثات مستقبلية مدفوعة أو التغييرات التقنية في عميل اللعبة أو نظام التشغيل أو الإيقاف المؤقت أو النهائي لتطوير CR1M Pro أو توزيعه.",
                    "لا يتحمّل المطوّر المستقل أو CR1M Pro بأي حال مسؤولية أي أضرار غير مباشرة أو عرضية أو خاصة أو تبعية أو فقدان بيانات أو أرباح أو وصول إلى حسابات، ولن يتجاوز إجمالي المسؤولية الكلية لأي مطالبة غير قابلة للاستبعاد المبلغ الفعلي الذي دفعته مقابل الترخيص ($9.99 USD أو $12.99 USD).",
                ],
            },
            LegalSection {
                heading: "9. التعديلات وقابلية الفصل والتواصل",
                paragraphs: &[
                    "يجوز لنا تحديث شروط الخدمة هذه دورياً لمواكبة التطورات التقنية أو القانونية أو بنية المدفوعات. يُعرض تاريخ آخر مراجعة أعلى هذه الوثيقة، ويُعد استمرارك في استخدام الموقع أو البرنامج قبولاً بالشروط المحدّثة، كما لا يؤثر بطلان أي بند على سريان بقية البنود.",
                    "لأي استفسار يتعلق بشروط الخدمة هذه أو الامتثال للترخيص، يرجى مراسلتنا عبر البريد support@cr1m.net.",
                ],
            },
        ],
    },
    privacy: LegalDocument {
        title: "إشعار الخصوصية",
        subtitle: "كيف يجمع CR1M Pro الحد الأدنى فقط من البيانات التقنية والمعاملاتية ويحميها عبر موقع cr1m.net وتطبيق سطح المكتب.",
        summary_badge: "الخصوصية أولاً \u{00B7} تحقق خفيف عبر الإنترنت \u{00B7} صفر تتبع إعلاني",
        summary_text: "لا نجمع سوى الحد الأدنى الضروري لتسليم التحميلات وتأكيد المدفوعات والتحقق من مقعد الترخيص لجهاز واحد عبر معرّف تثبيت تشفيري عشوائي خالٍ من بيانات العتاد. لا نبيع بياناتك أبداً ولا نستخدم أي أدوات تتبع إعلانية.",
        sections: &[
            LegalSection {
                heading: "1. متحكم البيانات ومعلومات التواصل",
                paragraphs: &[
                    "يوضّح إشعار الخصوصية هذا كيفية معالجة CR1M Pro، مشغّل موقع https://cr1m.net، للمعلومات الشخصية والتقنية عند تصفّحك للموقع أو تحميلك لوحدة التجربة لمدة 15 دقيقة أو شرائك للترخيص الدائم أو تفعيلك لأداة CR1M Pro على Windows.",
                    "لجميع استفسارات الخصوصية أو طلبات الوصول إلى البيانات أو حذفها، يمكنك التواصل معنا مباشرة عبر البريد support@cr1m.net.",
                ],
            },
            LegalSection {
                heading: "2. فئات المعلومات التي نجمعها",
                paragraphs: &[
                    "عند شراء ترخيص أو مراسلة الدعم، نعالج بيانات معاملات محدودة تشمل عنوان البريد الإلكتروني لتسليم المفتاح، ومعرّف الطلب، وحالة الدفع، والعملة المختارة، ومراجع التأكيد الواردة من مزود الدفع، وطابع وقت الموافقة على الشروط، وبصمة SHA256 غير قابلة للعكس لعنوان IP للحماية من الاحتيال والنزاعات. وعند تفعيل ترخيص CR1M Pro مدفوع، يخزّن الخادم معرّف تثبيت تشفيري عشوائي خالٍ من العتاد ومفتاحاً عاماً يُنشأ على تثبيت Windows الخاص بك، إضافة إلى سجلات شبكة مهشّرة قصيرة الأجل للحماية من التسريب تُحذف بعد 48 ساعة. وعند تشغيل التجربة المجانية لمدة 15 دقيقة، يتلقى الخادم فقط بصمة SHA256 أحادية الاتجاه لمعرّف العتاد وبصمة IP لتتبع رصيد الدقائق ال 15 للتجربة.",
                    "عند تصفّحك لموقع cr1m.net، تعالج البنية السحابية الطرفية في Cloudflare مؤقتاً بيانات طلب HTTP القياسية بما في ذلك عنوان IP ورمز الدولة حصراً لتوصيل المحتوى وتطبيق حدود الحماية من إساءة الاستخدام وتحديد اللغة الأولية تلقائياً وإحصاء عدد التحميلات بشكل مجهول الهوية.",
                ],
            },
            LegalSection {
                heading: "3. المعلومات التي نمتنع عمداً عن جمعها",
                paragraphs: &[
                    "لا نجمع ولا نطّلع ولا نخزّن أبداً أرقام البطاقات البنكية أو رموز CVV أو بيانات الحسابات المصرفية أو المفاتيح الخاصة لمحافظ العملات الرقمية، إذ تتولى بوابات الدفع الخارجية معالجة أدوات الدفع بالكامل. ولا يقرأ التفعيل المدفوع ولا يرسل الأرقام التسلسلية للوحة الأم أو المعالج أو الأقراص أو كرت الشاشة، كما لا نخزّن أبداً معرّفات عتاد التجربة الخام بصيغة نصية.",
                    "أثناء لعب World of Tanks Blitz مع تفعيل CR1M Pro، يرسل التطبيق إلى cr1m.net فقط نبضات تحقق خفيفة ودورية للجلسة وفحوصات قراءة فقط للتحديثات الموقّعة. لا يجمع التطبيق تسجيلات اللعب أو ضغطات لوحة المفاتيح أو كلمات المرور أو سجل التصفح أو أي قياسات سلوكية، ويخلو موقع cr1m.net تماماً من وحدات التتبع الإعلانية الخارجية.",
                ],
            },
            LegalSection {
                heading: "4. أغراض المعالجة والأسس القانونية",
                paragraphs: &[
                    "نعالج سجلات الطلبات والبريد الإلكتروني للإيصال ومعرّفات المقعد التشفيرية الخالية من العتاد بالقدر اللازم حصراً لتنفيذ العقد المبرم معك: تسليم مفتاح الترخيص الرقمي والتحقق من الجلسة النشطة على جهاز واحد ودعم تبديل الأجهزة وتقديم الدعم الفني.",
                    "نعالج بيانات أمان الشبكة المؤقتة وسجلات الحماية من التسريب المهشّرة لمدة 48 ساعة وسجلات الحد من الطلبات استناداً إلى مصلحتنا المشروعة في حماية cr1m.net والمشترين الشرعيين من الهجمات الآلية وتسريب المفاتيح والاحتيال، ونحتفظ بسجلات المعاملات بالقدر المطلوب للوفاء بالالتزامات المالية وحل النزاعات.",
                ],
            },
            LegalSection {
                heading: "5. التخزين المحلي للمتصفح وملفات التعريف الضرورية",
                paragraphs: &[
                    "يستخدم موقع cr1m.net مفاتيح localStorage ضرورية في المتصفح فقط لحفظ لغة الواجهة التي تختارها يدوياً (الإنجليزية أو الروسية أو الأوكرانية أو العربية) ومظهر العرض المفضل لديك (تلقائي أو داكن أو فاتح).",
                    "لا نضع ملفات تعريف إعلانية أو ملفات تتبع عابرة للمواقع أو منارات إعادة استهداف. وتعمل تحديات الأمان الضرورية مثل Cloudflare Turnstile عند تفعيلها أثناء الدفع حصراً للتمييز بين المستخدمين الحقيقيين والروبوتات الآلية.",
                ],
            },
            LegalSection {
                heading: "6. البنية التحتية الخارجية ومزودو الدفع",
                paragraphs: &[
                    "لا نشارك البيانات التقنية أو المعاملاتية إلا مع مزودي البنية التحتية المختارين بعناية واللازمين لتشغيل الخدمة: شركة Cloudflare Inc. (الاستضافة الطرفية وقاعدة بيانات D1 وتسليم الملفات عبر R2 والحماية من هجمات حجب الخدمة)، و NOWPayments (تسوية العملات الرقمية)، و PayPal (الدفع عبر PayPal والبطاقة)، و Resend و Brevo (إرسال إيصالات التراخيص ورسائل استعادة المفاتيح).",
                    "لا نبيع ولا نؤجّر ولا نتاجر بمعلوماتك الشخصية أبداً لصالح وسطاء البيانات أو المعلنين أو أي جهات خارجية غير ذات صلة. ويخضع كل مزود دفع وبريد خارجي لسياسة الخصوصية المستقلة الخاصة به.",
                ],
            },
            LegalSection {
                heading: "7. الضمانات الأمنية",
                paragraphs: &[
                    "تُشفّر جميع الاتصالات بين متصفحك وتطبيق CR1M Pro وموقع cr1m.net أثناء النقل باستخدام بروتوكول HTTPS الحديث مع سياسة HSTS الصارمة. كما تُوثّق إشعارات الدفع بتواقيع HMAC التشفيرية، ويُحمى الاستعلام عن حالة الطلب برموز تحقق مهشّرة، وتطبّق استجابات الخادم رؤوس أمان Content Security Policy صارمة.",
                    "ورغم أنه لا يمكن ضمان مناعة مطلقة لأي وسيلة نقل عبر الإنترنت، فإننا نطبّق باستمرار دفاعاً متعدد الطبقات لحماية سلامة التراخيص وسجلات العملاء من الوصول غير المصرح به.",
                ],
            },
            LegalSection {
                heading: "8. الاحتفاظ بالبيانات والنقل الدولي",
                paragraphs: &[
                    "يُحتفظ بمفاتيح الترخيص ومعرّفات المقعد التشفيرية النشطة وسجلات الطلبات الأساسية طوال مدة صلاحية ترخيصك الدائم لكي تتمكن من الاستمرار في استخدام CR1M Pro وتبديل الأجهزة واستعادة مفتاحك والتحقق من حالة المفتاح في أي وقت. وتُحذف سجلات الحماية من التسريب المهشّرة تلقائياً بعد 48 ساعة. وتُحفظ رسائل الدعم الاختيارية فقط للفترة اللازمة لمعالجة طلبك أو الوفاء بالمتطلبات القانونية.",
                    "نظراً لأن Cloudflare تشغّل شبكة عالمية موزعة، قد تُعالج الطلبات التقنية وسجلات قاعدة البيانات بأمان خارج بلد إقامتك وفقاً للضمانات القياسية لحماية نقل البيانات الدولي.",
                ],
            },
            LegalSection {
                heading: "9. حقوق الخصوصية وتحديثات الإشعار",
                paragraphs: &[
                    "بحسب قوانين حماية البيانات المعمول بها في منطقتك (بما فيها المنطقة الاقتصادية الأوروبية والمملكة المتحدة وكاليفورنيا وغيرها)، يحق لك طلب الوصول إلى بياناتك الشخصية التي نحتفظ بها أو تصحيح السجلات غير الدقيقة أو طلب الحذف حيثما لا ينطبق التزام قانوني أو وقائي من الاحتيال، وذلك عبر مراسلة support@cr1m.net.",
                    "لا يستهدف موقع cr1m.net الأطفال دون سن 13 عاماً (أو السن الأدنى الأعلى للموافقة الرقمية في بلدك)، ولا نجمع بيانات الأطفال عن علم. وتُنشر أي تحديثات جوهرية لإشعار الخصوصية على هذه الصفحة مع تحديث تاريخ السريان.",
                ],
            },
        ],
    },
    refund: LegalDocument {
        title: "سياسة عدم الاسترداد الصارمة",
        subtitle: "جميع مبيعات ترخيص CR1M Pro الدائم نهائية تماماً، لأننا نوفر نسخة مجانية مطابقة بنسبة 1:1 للنسخة التجارية لمدة 15 دقيقة للتجربة الكاملة قبل الشراء.",
        summary_badge: "جميع المبيعات نهائية \u{00B7} وحدة تجربة مجانية مطابقة 1:1",
        summary_text: "لا يُقبل أي استرداد مالي أو إرجاع أو استبدال تحت أي ظرف من الظروف. وحدة التجربة المجانية لمدة 15 دقيقة هي نسخة وظيفية مطابقة بنسبة 1:1 للبرنامج التجاري الكامل لتتحقق من الأداء والتوافق على جهازك قبل الالتزام بالدفع.",
        sections: &[
            LegalSection {
                heading: "1. نهائية جميع المبيعات وقاعدة عدم الاسترداد الصارمة",
                paragraphs: &[
                    "جميع عمليات شراء ترخيص CR1M Pro مدى الحياة (بالسعر القياسي $12.99 USD عبر PayPal والبطاقة أو $9.99 USD عبر خصم الدفع المباشر بالعملات الرقمية) نهائية تماماً وغير قابلة للاسترداد. بمجرد إرسال الدفع وتوليد مفتاح الترخيص الرقمي أو تسليمه، لا نقدم أي استرداد كامل أو جزئي أو رصيد أو استبدال أو إلغاء للطلب تحت أي ظرف من الظروف.",
                    "تنطبق هذه السياسة بشكل موحد على جميع وسائل الدفع والعملات والمناطق المدعومة، وتُعد شرطاً إلزامياً لاقتناء CR1M Pro.",
                ],
            },
            LegalSection {
                heading: "2. التطابق الوظيفي بنسبة 1:1 بين وحدة التجربة والنسخة التجارية",
                paragraphs: &[
                    "لإزالة أي قدر من عدم اليقين قبل الشراء، يتيح CR1M Pro لكل مشترٍ محتمل الوصول المجاني والمباشر إلى وحدة التجربة لمدة 15 دقيقة عبر https://cr1m.net دون أي تسجيل ودون الحاجة لبطاقة دفع.",
                    "تمثّل وحدة التجربة نسخة وظيفية مطابقة تماماً بنسبة 1:1 للوحدة التجارية المباعة. فهي تشغّل نفس الملف التنفيذي لنظام Windows بالضبط، وتطبّق نفس إزالة تسارع الماوس ومعالجة تأخر القناص ومحرك انتظام الإطارات حتى 225 FPS، وتحقق نفس التوافق التقني للنسخة المدفوعة بالكامل، ولا تختلف عنها إلا بمؤقت التجربة البالغ 15 دقيقة.",
                ],
            },
            LegalSection {
                heading: "3. مسؤولية التحقق الإلزامي قبل الشراء",
                paragraphs: &[
                    "نظراً لإمكانية تحميل وتشغيل نسخة مطابقة بنسبة 1:1 من البرنامج التجاري مباشرة على جهازك قبل دفع سنت واحد، تقع على عاتقك وحدك مسؤولية اختبار CR1M Pro على إصدار Windows لديك ومواصفات جهازك ومعدل تحديث شاشتك ونسخة World of Tanks Blitz التي تستخدمها (Steam أو WGC أو Microsoft Store) قبل الالتزام بالشراء.",
                    "لا تُؤهل مطالبات عدم توافق العتاد أو عدم كفاية تحسّن الإطارات أو تغيير الرأي أو الشراء العرضي أو عدم تجربة الوحدة المجانية مسبقاً أو تحديثات World of Tanks Blitz أو Windows اللاحقة أو عدم توفر تحديثات مستقبلية أو طرح ترقيات مدفوعة أو إيقاف التطوير للحصول على أي استرداد مالي أو مطالبة قانونية.",
                ],
            },
            LegalSection {
                heading: "4. التسليم الرقمي الفوري وتوليد مفتاح الترخيص الدائم",
                paragraphs: &[
                    "فور تأكيد الدفع، يقوم نظام الترخيص الآلي لدينا فوراً بتوليد وإصدار مفتاح ترخيص CR1M Pro تشفيري فريد جاهز للتفعيل الفوري على مقعد متصل لجهاز واحد.",
                    "ولأن مفاتيح التراخيص الرقمية غير الملموسة لا يمكن إرجاعها مادياً أو ضمان عدم نسخها بعد إصدارها، يُعد التسليم الرقمي مكتملاً وغير قابل للعكس في اللحظة التي يُولّد فيها المفتاح.",
                ],
            },
            LegalSection {
                heading: "5. الاعتراضات البنكية غير المصرح بها ونزاعات الدفع",
                paragraphs: &[
                    "يشكّل فتح اعتراض بنكي غير مبرر أو استرجاع دفع أو نزاع مالي احتيالي بعد استلام مفتاح ترخيص CR1M Pro صالح خرقاً مباشراً لشروط الخدمة الخاصة بنا.",
                    "عند حدوث نزاع، يُلغى مفتاح الترخيص المرتبط بالطلب فوراً وإلى الأبد، ونحتفظ بحق تقديم سجلات المعاملة الكاملة وطوابع وقت الموافقة على الشروط وسجلات التفعيل وتوثيق توفر وحدة التجربة المجانية المطابقة بنسبة 1:1 إلى مزود الدفع.",
                ],
            },
            LegalSection {
                heading: "6. استفسارات ما قبل الشراء والدعم الفني",
                paragraphs: &[
                    "رغم عدم قبول الاسترداد المالي مطلقاً، فإننا نقف بثبات خلف برنامجنا. إذا واجهتك أي مشكلة في التثبيت أو تأخر في استلام المفتاح أو استفسار حول التفعيل أثناء تجربة ال 15 دقيقة أو بعد الشراء، راسلنا على support@cr1m.net مع إرفاق معرّف الطلب ووصف موجز للمشكلة.",
                    "نشجع بشدة على حسم أي أسئلة تقنية مع فريق الدعم أثناء جلستك المجانية مع النسخة المطابقة بنسبة 1:1 قبل إتمام الدفع.",
                ],
            },
        ],
    },
    disclaimer: LegalDocument {
        title: "إخلاء مسؤولية عدم الارتباط بشركة Wargaming",
        subtitle: "إشعار رسمي بالاستقلالية الكاملة وملكية العلامات التجارية والتشغيل الحصري داخل وضع المستخدم في Windows.",
        summary_badge: "أداة مستقلة لطرف ثالث \u{00B7} دون أي ارتباط رسمي",
        summary_text: "طُوّر CR1M Pro بشكل مستقل للاعبي الكمبيوتر ولا يرتبط بأي صفة رسمية أو رعاية أو اعتماد مع شركة Wargaming Group Limited.",
        sections: &[
            LegalSection {
                heading: "1. البرمجية المستقلة وعدم الارتباط",
                paragraphs: &[
                    "CR1M Pro أداة تحسين مستقلة لنظام Windows طُوّرت للاعبين. لا يرتبط CR1M Pro بأي شكل، ولا يُعد تابعاً أو معتمداً أو مرخّصاً أو برعاية Wargaming Group Limited أو Wargaming.net أو World of Tanks أو World of Tanks Blitz بأي صفة رسمية.",
                    "لا توجد أي شراكة أو اعتماد أو شهادة أو علاقة رسمية بين CR1M Pro وأي ناشر ألعاب أو استوديو تطوير أو متجر رقمي مذكور في هذا الموقع.",
                ],
            },
            LegalSection {
                heading: "2. ملكية العلامات التجارية والإشارة للتوافق",
                paragraphs: &[
                    "جميع أسماء المنتجات والألعاب وعملاء التشغيل (بما فيها Steam و Wargaming Game Center و Microsoft Store) والشعارات والعلامات التجارية المذكورة في هذا الموقع مملوكة لأصحابها الشرعيين وتُذكر لأغراض وصف التوافق فقط.",
                    "أي إشارة إلى أسماء أو عناوين مملوكة لأطراف ثالثة ترد حصراً لغرض توضيح بيئات تشغيل الكمبيوتر التي صُمّم CR1M Pro للعمل إلى جانبها.",
                ],
            },
            LegalSection {
                heading: "3. التشغيل في وضع المستخدم والالتزام باللعب العادل",
                paragraphs: &[
                    "يعمل CR1M Pro حصرياً داخل وضع المستخدم القياسي في Windows لمعالجة تسارع الماوس وتأخر وضع القناص وثبات الإطارات فحسب، دون المساس بملفات اللعبة أو التوازن أو الكشف أو اتصالات الخادم.",
                    "يبقى المستخدم مسؤولاً بشكل مستقل عن الامتثال لجميع شروط خدمة الألعاب المعمول بها عند تثبيت أو تشغيل أي برمجيات خارجية على جهاز الكمبيوتر.",
                ],
            },
        ],
    },
};

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_legal_documents_present_and_synced() {
        for lang in UiLang::ALL {
            let b = legal_bundle(lang);
            assert!(!b.effective_date.is_empty());
            assert!(b.license_rules.len() >= 4);
            for tab in PolicyTab::ALL {
                let d = legal_doc(lang, tab);
                assert!(!d.title.is_empty());
                assert!(!d.summary_text.is_empty());
                assert!(d.sections.len() >= 3);
                for sec in d.sections {
                    assert!(!sec.heading.is_empty());
                    assert!(!sec.paragraphs.is_empty());
                    for p in sec.paragraphs {
                        assert!(!p.contains("offline after first activation"));
                        assert!(!p.contains("hardware-bound"));
                    }
                }
            }
        }
        assert_eq!(SUPPORT_EMAIL, "support@cr1m.net");
        assert_eq!(SITE_HOME_URL, "https://cr1m.net");
        assert_eq!(SITE_LICENSE_URL, "https://cr1m.net/license");
        assert_eq!(
            SITE_GITHUB_URL,
            "https://github.com/HashemGitHuubMaxxing/CR1M-Pro"
        );
        assert_eq!(SITE_KOFI_URL, "https://ko-fi.com/cr1mm");
        assert_eq!(PolicyTab::Terms.canonical_url(), SITE_TERMS_URL);
        assert_eq!(PolicyTab::Privacy.canonical_url(), SITE_PRIVACY_URL);
        assert_eq!(PolicyTab::Refund.canonical_url(), SITE_REFUND_URL);
        assert_eq!(PolicyTab::Disclaimer.canonical_url(), SITE_DISCLAIMER_URL);
    }
}
