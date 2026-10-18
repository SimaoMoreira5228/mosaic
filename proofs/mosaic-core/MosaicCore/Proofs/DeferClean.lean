import MosaicCore.Proofs.StmtTypes

namespace MosaicCore

def Stmt.cleanupOK : Stmt → Bool
  | .skip => true
  | .assign (.var _) (.int _) => true
  | .seq a b => a.cleanupOK && b.cleanupOK
  | _ => false

def Stmt.cleanupVars : Stmt → List Var
  | .assign (.var x) (.int _) => [x]
  | .seq a b => a.cleanupVars ++ b.cleanupVars
  | _ => []

def Stmt.applyClean (s : Stmt) (σ : AState) : AState :=
  match s with
  | .skip => σ
  | .assign (.var x) (.int _) => σ.update x fun j => { j with init := Init.avail, loans := [] }
  | .seq a b => b.applyClean (a.applyClean σ)
  | _ => σ

def CleanOK (σ : AState) (s : Stmt) : Prop :=
  s.cleanupOK = true ∧
    ∀ x ∈ s.cleanupVars, ∃ i, σ.lookup x = some i ∧ i.ty = Ty.int

def DefersInv (σ : AState) (ds : List (Bool × Stmt)) : Prop :=
  ∀ e ∈ ds, CleanOK σ e.2

theorem CleanOK.transfer {σ σ' : AState} {s : Stmt} (h : CleanOK σ s)
    (ht : ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty) :
    CleanOK σ' s := by
  obtain ⟨hok, hty⟩ := h
  refine ⟨hok, fun x hx => ?_⟩
  obtain ⟨i, hi, hity⟩ := hty x hx
  obtain ⟨j, hj, hjt⟩ := ht x i hi
  exact ⟨j, hj, hjt.trans hity⟩

theorem DefersInv.transfer {σ σ' : AState} {ds : List (Bool × Stmt)} (h : DefersInv σ ds)
    (ht : ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty) :
    DefersInv σ' ds :=
  fun e he => (h e he).transfer ht

theorem DefersInv.nil (σ : AState) : DefersInv σ [] := by
  intro e he
  simp at he

theorem DefersInv.cons {σ : AState} {e : Bool × Stmt} {ds : List (Bool × Stmt)}
    (he : CleanOK σ e.2) (hds : DefersInv σ ds) : DefersInv σ (e :: ds) := by
  intro x hx
  rcases List.mem_cons.mp hx with rfl | hx
  · exact he
  · exact hds x hx

theorem applyClean_lookup {s : Stmt} {σ : AState} (hok : s.cleanupOK = true) :
    ∀ x i, σ.lookup x = some i →
      ∃ j, (s.applyClean σ).lookup x = some j ∧ j.ty = i.ty := by
  induction s generalizing σ with
  | skip =>
    intro x i hi
    exact ⟨i, hi, rfl⟩
  | seq a b iha ihb =>
    intro x i hi
    have hok' := hok
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok'
    obtain ⟨j1, hj1, hty1⟩ := iha hok'.1 x i hi
    obtain ⟨j2, hj2, hty2⟩ := ihb hok'.2 x j1 hj1
    exact ⟨j2, hj2, hty2.trans hty1⟩
  | assign target value =>
    cases target with
    | var x =>
      cases value with
      | int n =>
        intro y i hy
        simp only [Stmt.applyClean]
        rw [update_lookup, hy]
        by_cases hyx : y = x
        · subst hyx
          exact ⟨{ i with init := Init.avail, loans := [] }, by simp, rfl⟩
        · exact ⟨i, by simp [hyx], rfl⟩
      | _ => simp [Stmt.cleanupOK] at hok
    | fst _ => simp [Stmt.cleanupOK] at hok
    | snd _ => simp [Stmt.cleanupOK] at hok
    | deref _ => simp [Stmt.cleanupOK] at hok
  | letIn _ _ _ => simp [Stmt.cleanupOK] at hok
  | cond _ _ _ => simp [Stmt.cleanupOK] at hok
  | matchEnum _ _ _ _ _ => simp [Stmt.cleanupOK] at hok
  | tryEnum _ _ _ => simp [Stmt.cleanupOK] at hok
  | whileLoop _ _ => simp [Stmt.cleanupOK] at hok
  | deferIn _ _ => simp [Stmt.cleanupOK] at hok
  | errDeferIn _ _ => simp [Stmt.cleanupOK] at hok
  | repeatN _ _ => simp [Stmt.cleanupOK] at hok
  | consume _ => simp [Stmt.cleanupOK] at hok
  | ret _ => simp [Stmt.cleanupOK] at hok

theorem applyClean_keys {s : Stmt} {σ : AState} (hok : s.cleanupOK = true) :
    (s.applyClean σ).map Prod.fst = σ.map Prod.fst := by
  induction s generalizing σ with
  | skip => rfl
  | seq a b iha ihb =>
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok
    simp only [Stmt.applyClean]
    rw [ihb hok.2, iha hok.1]
  | assign target value =>
    cases target with
    | var x =>
      cases value with
      | int n =>
        simp only [Stmt.applyClean]
        exact update_keys σ x _
      | _ => simp [Stmt.cleanupOK] at hok
    | fst _ => simp [Stmt.cleanupOK] at hok
    | snd _ => simp [Stmt.cleanupOK] at hok
    | deref _ => simp [Stmt.cleanupOK] at hok
  | letIn _ _ _ => simp [Stmt.cleanupOK] at hok
  | cond _ _ _ => simp [Stmt.cleanupOK] at hok
  | matchEnum _ _ _ _ _ => simp [Stmt.cleanupOK] at hok
  | tryEnum _ _ _ => simp [Stmt.cleanupOK] at hok
  | whileLoop _ _ => simp [Stmt.cleanupOK] at hok
  | deferIn _ _ => simp [Stmt.cleanupOK] at hok
  | errDeferIn _ _ => simp [Stmt.cleanupOK] at hok
  | repeatN _ _ => simp [Stmt.cleanupOK] at hok
  | consume _ => simp [Stmt.cleanupOK] at hok
  | ret _ => simp [Stmt.cleanupOK] at hok

theorem lookup_of_mem_nodup {α β : Type} [BEq α] [LawfulBEq α] :
    ∀ (l : List (α × β)), (l.map Prod.fst).Nodup →
      ∀ (x : α) (b : β), (x, b) ∈ l → l.lookup x = some b := by
  intro l hn x b h
  induction l with
  | nil => simp at h
  | cons e rest ih =>
    obtain ⟨y, c⟩ := e
    simp only [List.map_cons, List.nodup_cons] at hn
    simp only [List.mem_cons, Prod.mk.injEq] at h
    rcases h with ⟨rfl, rfl⟩ | h
    · simp [List.lookup]
    · have hxy : x ≠ y := fun e => by
        subst e
        exact hn.1 (List.mem_map.mpr ⟨(x, b), h, rfl⟩)
      have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb, ih hn.2 h]

theorem allLinearMoved_update_int {σ : AState} {x : Var} (hN : NodupKeys σ)
    (hx : ∃ i, σ.lookup x = some i ∧ i.ty = Ty.int)
    (hA : allLinearMoved σ = true) :
    allLinearMoved (σ.update x fun j => { j with init := Init.avail, loans := [] }) = true := by
  unfold allLinearMoved at hA ⊢
  rw [List.all_eq_true] at hA ⊢
  intro e he
  unfold AState.update at he
  rw [List.mem_map] at he
  obtain ⟨⟨z, k⟩, hz, rfl⟩ := he
  by_cases hzx : z = x
  · subst hzx
    simp only [ite_true]
    have hty : k.ty = Ty.int := by
      obtain ⟨i, hi, hity⟩ := hx
      have hlk : σ.lookup z = some k :=
        lookup_of_mem_nodup σ (by simpa [NodupKeys] using hN) z k hz
      rw [hi] at hlk
      cases hlk
      exact hity
    simp [hty, Ty.hasLinear]
  · simp only [hzx, ite_false]
    exact hA (z, k) hz

theorem applyClean_allLinearMoved {s : Stmt} (hNσ : NodupKeys σ) (hclean : CleanOK σ s)
    (hA : allLinearMoved σ = true) : allLinearMoved (s.applyClean σ) = true := by
  revert hNσ hclean hA
  induction s generalizing σ with
  | skip => intro _ _ hA; exact hA
  | seq a b iha ihb =>
    intro hN hclean hA
    obtain ⟨hok, hty⟩ := hclean
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok
    have hca : CleanOK σ a := ⟨hok.1, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    have hcb : CleanOK σ b := ⟨hok.2, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    simp only [Stmt.applyClean]
    have hAs : allLinearMoved (a.applyClean σ) = true := iha hN hca hA
    have hns : NodupKeys (a.applyClean σ) := by
      unfold NodupKeys at hN ⊢
      rw [applyClean_keys hok.1]
      exact hN
    have hcb' : CleanOK (a.applyClean σ) b :=
      hcb.transfer (applyClean_lookup hok.1)
    exact ihb hns hcb' hAs
  | assign target value =>
    intro hN hclean hA
    obtain ⟨hok, hty⟩ := hclean
    cases target with
    | var x =>
      cases value with
      | int n =>
        simp only [Stmt.applyClean]
        exact allLinearMoved_update_int hN (hty x (by simp [Stmt.cleanupVars])) hA
      | _ => simp [Stmt.cleanupOK] at hok
    | fst _ => simp [Stmt.cleanupOK] at hok
    | snd _ => simp [Stmt.cleanupOK] at hok
    | deref _ => simp [Stmt.cleanupOK] at hok
  | letIn _ _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | cond _ _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | matchEnum _ _ _ _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | tryEnum _ _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | whileLoop _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | deferIn _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | errDeferIn _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | repeatN _ _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | consume _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean
  | ret _ => intro _ hclean _; simp [CleanOK, Stmt.cleanupOK] at hclean

theorem checkAssign_clean (sigs : List Sig) (σ : AState) (x : Var) (n : Int)
    (hx : ∃ i, σ.lookup x = some i ∧ i.ty = Ty.int) :
    checkAssign sigs σ [] (.var x) (.int n) =
      .ok (σ.update x fun j => { j with init := Init.avail, loans := [] }) := by
  obtain ⟨i, hi, hty⟩ := hx
  simp [checkAssign, checkExpr, analyze, hi, require, requireFree, loansConflict, hty,
    Ty.hasLinear, Init.avail, loansFor, Ty.hasBorrow, bind, Except.bind, pure, Except.pure]

theorem run_cleanup (sigs : List Sig) :
    ∀ (s : Stmt) (S : AState), CleanOK S s →
      ∀ (c : Config) (rest : List Task),
        Inv S c 0 → (c.result.map Val.refs).getD [] = [] →
        ∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧
          Inv (s.applyClean S) c' 0 ∧ c'.env = c.env ∧ c'.result = c.result ∧
          c'.defers = c.defers
  | .skip, S, hclean, c, rest, hI, hres => by
    refine ⟨c, Reaches.single ?_, hI, rfl, rfl, rfl⟩
    simp [step, stepStmt, Config.withKs, Stmt.applyClean]
  | .seq a b, S, hclean, c, rest, hI, hres => by
    obtain ⟨hok, hty⟩ := hclean
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok
    have hca : CleanOK S a := ⟨hok.1, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    have hcb : CleanOK S b := ⟨hok.2, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    have hseq : step sigs (c.withKs (Task.run (.seq a b) :: rest)) =
        some (c.withKs (Task.run a :: Task.run b :: rest)) := by
      simp [step, stepStmt, Config.withKs]
    obtain ⟨c1, hr1, hI1, he1, hresA, hde1⟩ :=
      run_cleanup sigs a S hca c (Task.run b :: rest) hI hres
    have hcleanB : CleanOK (a.applyClean S) b :=
      hcb.transfer (applyClean_lookup hok.1)
    have hres1 : (c1.result.map Val.refs).getD [] = [] := by rw [hresA]; exact hres
    obtain ⟨c2, hr2, hI2, he2, hresB, hde2⟩ :=
      run_cleanup sigs b (a.applyClean S) hcleanB c1 rest hI1 hres1
    refine ⟨c2, Reaches.step hseq (Reaches.trans hr1 hr2), hI2,
      by rw [he2, he1], by rw [hresB, hresA], by rw [hde2, hde1]⟩
  | .assign target value, S, hclean, c, rest, hI, hres => by
    cases target with
    | var x =>
      cases value with
      | int n =>
        obtain ⟨_, hty⟩ := hclean
        have hx : ∃ i, S.lookup x = some i ∧ i.ty = Ty.int :=
          hty x (by simp [Stmt.cleanupVars])
        have hchk := checkAssign_clean sigs S x n hx
        have hrun := run_assign_var sigs S (S.update x fun j => { j with init := Init.avail, loans := [] })
          [] x (.int n) (by simp [Expr.fragOK]) hchk
        obtain ⟨c', hr, hI', he', hres', hde', _⟩ := hrun c rest 0 hI hres
        exact ⟨c', hr, hI', he', hres', hde'⟩
      | _ => simp [CleanOK, Stmt.cleanupOK] at hclean
    | fst _ => simp [CleanOK, Stmt.cleanupOK] at hclean
    | snd _ => simp [CleanOK, Stmt.cleanupOK] at hclean
    | deref _ => simp [CleanOK, Stmt.cleanupOK] at hclean
  | .letIn _ _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .cond _ _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .matchEnum _ _ _ _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .tryEnum _ _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .whileLoop _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .deferIn _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .errDeferIn _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .repeatN _ _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .consume _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .ret _, _, hclean, _, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean


def cleanFold (ds : List (Bool × Stmt)) (σ : AState) : AState :=
  ds.foldl (fun σ e => e.2.applyClean σ) σ

theorem run_defers (sigs : List Sig) :
    ∀ (ds : List (Bool × Stmt)) (S : AState) (c : Config) (rest : List Task),
      DefersInv S ds → Inv S c 0 → (c.result.map Val.refs).getD [] = [] →
      ∃ S' c', S' = cleanFold ds S ∧
        Reaches sigs (c.withKs ((ds.map fun e => Task.run e.2) ++ rest)) (c'.withKs rest) ∧
        Inv S' c' 0 ∧ c'.env = c.env ∧ c'.result = c.result ∧ c'.defers = c.defers
  | [], S, c, rest, _, hI, _ => by
    exact ⟨S, c, rfl, Reaches.refl (c.withKs rest), hI, rfl, rfl, rfl⟩
  | e :: ds, S, c, rest, hInv, hI, hres => by
    have he : CleanOK S e.2 := hInv e (by simp)
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ :=
      run_cleanup sigs e.2 S he c ((ds.map fun e => Task.run e.2) ++ rest) hI hres
    have hRes1 : (c1.result.map Val.refs).getD [] = [] := by rw [hres1]; exact hres
    have hInvTail : DefersInv (e.2.applyClean S) ds := by
      intro x hx
      exact (hInv x (by simp [hx])).transfer (applyClean_lookup he.1)
    obtain ⟨S', c2, hfold, hr2, hI2, he2, hres2, hde2⟩ :=
      run_defers sigs ds (e.2.applyClean S) c1 rest hInvTail hI1 hRes1
    refine ⟨S', c2, ?_, Reaches.trans hr1 (by simpa using hr2), hI2, by rw [he2, he1],
      by rw [hres2, hres1], by rw [hde2, hde1]⟩
    rw [hfold]
    rfl

theorem cleanFold_inv (ds : List (Bool × Stmt)) :
    ∀ (S : AState), DefersInv S ds → NodupKeys S → allLinearMoved S = true →
      NodupKeys (cleanFold ds S) ∧ allLinearMoved (cleanFold ds S) = true
  | S, hInv, hN, hA => by
    cases ds with
    | nil => exact ⟨hN, hA⟩
    | cons e ds =>
      have he : CleanOK S e.2 := hInv e (by simp)
      have hok := he.1
      have hN1 : NodupKeys (e.2.applyClean S) := by
        unfold NodupKeys at hN ⊢
        rw [applyClean_keys hok]
        exact hN
      have hA1 : allLinearMoved (e.2.applyClean S) = true :=
        applyClean_allLinearMoved hN he hA
      have hInvTail : DefersInv (e.2.applyClean S) ds := by
        intro x hx
        exact (hInv x (by simp [hx])).transfer (applyClean_lookup hok)
      exact cleanFold_inv ds (e.2.applyClean S) hInvTail hN1 hA1


theorem lookup_unique {α β : Type} [BEq α] [LawfulBEq α] :
    ∀ (l : List (α × β)) (x : α) (a b : β), l.lookup x = some a → l.lookup x = some b → a = b := by
  intro l x a b ha hb
  induction l with
  | nil => simp [List.lookup] at ha
  | cons e rest ih =>
    obtain ⟨y, c⟩ := e
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at ha hb
      exact ha.symm.trans hb
    · have hbeq : (x == y) = false := beq_false_of_ne hxy
      simp only [List.lookup, hbeq, ite_false] at ha hb
      exact ih ha hb

theorem cleanup_check_spec (sigs : List Sig) :
    ∀ (s : Stmt) (σ σ' : AState) (live : List Var),
      s.cleanupOK = true → checkStmt sigs σ live s = .ok σ' →
      s.applyClean σ = σ' ∧ CleanOK σ s ∧
        σ'.map Prod.fst = σ.map Prod.fst ∧
        ∀ x i, σ.lookup x = some i → ∃ j, σ'.lookup x = some j ∧ j.ty = i.ty
  | .skip, σ, σ', live, _, h => by
    unfold checkStmt at h
    have hσ : σ' = σ := (pure_ok.mp h.symm)
    subst hσ
    exact ⟨rfl, ⟨rfl, fun x hx => by simp [Stmt.cleanupVars] at hx⟩, rfl,
      fun x i hi => ⟨i, hi, rfl⟩⟩
  | .seq a b, σ, σ', live, hok, h => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok
    obtain ⟨ha, hb⟩ := hok
    obtain ⟨hap, hca, hka, hta⟩ :=
      cleanup_check_spec sigs a σ σ1 (b.vars ++ live) ha h1
    obtain ⟨hbp, hcb, hkb, htb⟩ :=
      cleanup_check_spec sigs b σ1 σ' live hb h2
    refine ⟨by simp only [Stmt.applyClean]; rw [hap, hbp], ⟨by simp [Stmt.cleanupOK, hca.1, hcb.1], ?_⟩,
      by rw [hkb, hka], fun x i hi => ?_⟩
    · intro x hx
      simp only [Stmt.cleanupVars, List.mem_append] at hx
      rcases hx with hx | hx
      · exact hca.2 x hx
      · obtain ⟨i1, hi1, hity1⟩ := hcb.2 x hx
        have hmem : x ∈ σ.map Prod.fst := by
          rw [← hka]
          exact key_of_lookup _ _ _ hi1
        obtain ⟨i0, hi0⟩ := lookup_some_of_key σ x hmem
        obtain ⟨i2, hi2, hti2⟩ := hta x i0 hi0
        have heq : i2 = i1 := lookup_unique _ _ _ _ hi2 hi1
        subst heq
        exact ⟨i0, hi0, by rw [← hti2, hity1]⟩
    · obtain ⟨j1, hj1, hty1⟩ := hta x i hi
      obtain ⟨j2, hj2, hty2⟩ := htb x j1 hj1
      exact ⟨j2, hj2, hty2.trans hty1⟩
  | .assign target value, σ, σ', live, hok, h => by
    have hca : checkAssign sigs σ live target value = .ok σ' := by
      unfold checkStmt at h
      exact h
    cases target with
    | var x =>
      cases value with
      | int n =>
        obtain ⟨tr, i, ht, hlk, hty, hlin, hres⟩ := assign_var_full hca
        have htr : tr = ⟨Ty.int, [], σ⟩ := (Except.ok.inj ht).symm
        have htyint : i.ty = Ty.int := by rw [hty, htr]
        have hlk' : σ.lookup x = some i := by rw [htr] at hlk; exact hlk
        have hres' : σ' = σ.update x fun j => { j with init := Init.avail, loans := [] } := by
          rw [hres, htr]
          simp [loansFor]
        refine ⟨by simp only [Stmt.applyClean]; exact hres'.symm, ⟨rfl, ?_⟩, ?_, ?_⟩
        · intro y hy
          simp only [Stmt.cleanupVars, List.mem_singleton] at hy
          subst hy
          exact ⟨i, hlk', htyint⟩
        · rw [hres']
          exact update_keys σ x _
        · intro y j hy
          rw [hres', update_lookup, hy]
          by_cases hyx : y = x
          · subst hyx
            exact ⟨{ j with init := Init.avail, loans := [] }, by simp, rfl⟩
          · exact ⟨j, by simp [hyx], rfl⟩
      | _ => simp [Stmt.cleanupOK] at hok
    | fst _ => simp [Stmt.cleanupOK] at hok
    | snd _ => simp [Stmt.cleanupOK] at hok
    | deref _ => simp [Stmt.cleanupOK] at hok
  | .letIn _ _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .cond _ _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .matchEnum _ _ _ _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .tryEnum _ _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .whileLoop _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .deferIn _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .errDeferIn _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .repeatN _ _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .consume _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok
  | .ret _, _, _, _, hok, _ => by simp [Stmt.cleanupOK] at hok

theorem CleanOK.of_check (sigs : List Sig) (s : Stmt) (σ σ' : AState) (live : List Var)
    (hok : s.cleanupOK = true) (h : checkStmt sigs σ live s = .ok σ') :
    CleanOK σ s :=
  (cleanup_check_spec sigs s σ σ' live hok h).2.1

theorem applyClean_eq_check (sigs : List Sig) (s : Stmt) (σ σ' : AState) (live : List Var)
    (hok : s.cleanupOK = true) (h : checkStmt sigs σ live s = .ok σ') :
    s.applyClean σ = σ' :=
  (cleanup_check_spec sigs s σ σ' live hok h).1

end MosaicCore
